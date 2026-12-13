#include "debug/dap_server.hpp"
#include "ir/ir_builder.hpp"
#include "ir/ir_vm.hpp"
#include "runtime/hx_internal.hpp"
#include "sema/modules.hpp"
#include "sema/sema.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace hexal {

namespace {

// Minimal self-contained JSON DOM for DAP protocol
struct DJson {
    enum Kind { Null, Bool, Num, Str, Arr, Obj } kind = Null;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<DJson> arr;
    std::map<std::string, DJson> obj;

    static DJson nil() { return {}; }
    static DJson boolean(bool v) { DJson j; j.kind = Bool; j.b = v; return j; }
    static DJson number(double v) { DJson j; j.kind = Num; j.num = v; return j; }
    static DJson text(std::string s) { DJson j; j.kind = Str; j.str = std::move(s); return j; }
    static DJson array() { DJson j; j.kind = Arr; return j; }
    static DJson object() { DJson j; j.kind = Obj; return j; }

    const DJson* get(const std::string& k) const {
        if (kind != Obj) return nullptr;
        auto it = obj.find(k);
        return it == obj.end() ? nullptr : &it->second;
    }
    std::string asStr(const std::string& def = "") const { return kind == Str ? str : def; }
    int asInt(int def = 0) const { return kind == Num ? static_cast<int>(num) : def; }
    bool asBool(bool def = false) const { return kind == Bool ? b : def; }
};

std::string dEscape(const std::string& s) {
    std::string r = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default:
                if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); r += buf; }
                else r += static_cast<char>(c);
        }
    }
    return r + "\"";
}

std::string dDump(const DJson& v) {
    switch (v.kind) {
        case DJson::Null: return "null";
        case DJson::Bool: return v.b ? "true" : "false";
        case DJson::Num:
            if (static_cast<double>(static_cast<int64_t>(v.num)) == v.num)
                return std::to_string(static_cast<int64_t>(v.num));
            { std::ostringstream o; o << v.num; return o.str(); }
        case DJson::Str: return dEscape(v.str);
        case DJson::Arr: {
            std::string r = "[";
            for (size_t i = 0; i < v.arr.size(); ++i) { if (i) r += ","; r += dDump(v.arr[i]); }
            return r + "]";
        }
        case DJson::Obj: {
            std::string r = "{";
            bool first = true;
            for (const auto& kv : v.obj) {
                if (!first) r += ",";
                first = false;
                r += dEscape(kv.first) + ":" + dDump(kv.second);
            }
            return r + "}";
        }
    }
    return "null";
}

class DParser {
    const std::string& s_;
    size_t p_ = 0;
    void ws() { while (p_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[p_]))) ++p_; }
    std::string parseStr() {
        if (p_ >= s_.size() || s_[p_] != '"') return "";
        ++p_;
        std::string r;
        while (p_ < s_.size()) {
            char c = s_[p_++];
            if (c == '"') break;
            if (c == '\\' && p_ < s_.size()) {
                char e = s_[p_++];
                if (e == 'n') r += '\n';
                else if (e == 'r') r += '\r';
                else if (e == 't') r += '\t';
                else r += e;
            } else r += c;
        }
        return r;
    }
public:
    explicit DParser(const std::string& s) : s_(s) {}
    DJson parse() {
        ws();
        if (p_ >= s_.size()) return DJson::nil();
        char c = s_[p_];
        if (c == '"') return DJson::text(parseStr());
        if (c == '{') {
            ++p_;
            DJson o = DJson::object();
            ws();
            if (p_ < s_.size() && s_[p_] == '}') { ++p_; return o; }
            while (p_ < s_.size()) {
                ws(); std::string k = parseStr();
                ws(); if (p_ < s_.size() && s_[p_] == ':') ++p_;
                o.obj[k] = parse();
                ws();
                if (p_ < s_.size() && s_[p_] == ',') { ++p_; continue; }
                if (p_ < s_.size() && s_[p_] == '}') { ++p_; break; }
                break;
            }
            return o;
        }
        if (c == '[') {
            ++p_;
            DJson a = DJson::array();
            ws();
            if (p_ < s_.size() && s_[p_] == ']') { ++p_; return a; }
            while (p_ < s_.size()) {
                a.arr.push_back(parse());
                ws();
                if (p_ < s_.size() && s_[p_] == ',') { ++p_; continue; }
                if (p_ < s_.size() && s_[p_] == ']') { ++p_; break; }
                break;
            }
            return a;
        }
        if (s_.compare(p_, 4, "true") == 0) { p_ += 4; return DJson::boolean(true); }
        if (s_.compare(p_, 5, "false") == 0) { p_ += 5; return DJson::boolean(false); }
        if (s_.compare(p_, 4, "null") == 0) { p_ += 4; return DJson::nil(); }
        size_t st = p_;
        if (c == '-') ++p_;
        while (p_ < s_.size() && (std::isdigit(static_cast<unsigned char>(s_[p_])) || s_[p_] == '.' || s_[p_] == 'e' || s_[p_] == 'E' || s_[p_] == '+' || s_[p_] == '-')) ++p_;
        try { return DJson::number(std::stod(s_.substr(st, p_ - st))); } catch (...) { return DJson::number(0); }
    }
};

std::string normalizeFileKey(const std::string& p) {
    std::error_code ec;
    fs::path fp = fs::weakly_canonical(fs::u8path(p), ec);
    std::string s = ec ? p : fp.string();
    std::replace(s.begin(), s.end(), '\\', '/');
#ifdef _WIN32
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#endif
    return s;
}

struct DapVarSnapshot {
    std::string name;
    std::string value;
    std::string type;
};

struct DapFrameSnapshot {
    int id = 1;
    std::string name;
    std::string sourcePath;
    int line = 1;
    std::vector<DapVarSnapshot> locals;
};

enum class StepMode { Continue, StepIn, StepOver, StepOut };

class DapSession {
public:
    explicit DapSession(int outFd) : outFd_(outFd) {}
    ~DapSession() { stopVm(); }

    void sendRaw(const DJson& msg) {
        std::lock_guard<std::mutex> lk(ioMtx_);
        std::string body = dDump(msg);
        std::string pkt = "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
#ifdef _WIN32
        _write(outFd_, pkt.data(), static_cast<unsigned int>(pkt.size()));
#else
        (void)write(outFd_, pkt.data(), pkt.size());
#endif
    }

    void sendEvent(const std::string& eventName, DJson body = DJson::object()) {
        DJson ev = DJson::object();
        ev.obj["seq"] = DJson::number(seq_++);
        ev.obj["type"] = DJson::text("event");
        ev.obj["event"] = DJson::text(eventName);
        if (!body.obj.empty()) ev.obj["body"] = std::move(body);
        sendRaw(ev);
    }

    void sendResponse(int reqSeq, const std::string& cmd, bool ok, DJson body = DJson::object(), const std::string& errMsg = "") {
        DJson resp = DJson::object();
        resp.obj["seq"] = DJson::number(seq_++);
        resp.obj["type"] = DJson::text("response");
        resp.obj["request_seq"] = DJson::number(reqSeq);
        resp.obj["success"] = DJson::boolean(ok);
        resp.obj["command"] = DJson::text(cmd);
        if (!ok && !errMsg.empty()) resp.obj["message"] = DJson::text(errMsg);
        if (!body.obj.empty()) resp.obj["body"] = std::move(body);
        sendRaw(resp);
    }

    bool readMessage(DJson& out) {
        std::string line;
        int contentLen = -1;
        while (std::getline(std::cin, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) break;
            if (line.rfind("Content-Length:", 0) == 0) {
                try { contentLen = std::stoi(line.substr(15)); } catch (...) {}
            }
        }
        if (contentLen <= 0 || !std::cin) return false;
        std::string body(static_cast<size_t>(contentLen), '\0');
        std::cin.read(body.data(), contentLen);
        if (std::cin.gcount() < contentLen) return false;
        DParser p(body);
        out = p.parse();
        return true;
    }

    void captureState(HxRuntimeAPI* rt, const std::vector<VMFrameView>& stack) {
        frames_.clear();
        globals_.clear();

        int fid = 1;
        for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
            DapFrameSnapshot fs;
            fs.id = fid++;
            fs.name = it->nom;
            fs.sourcePath = it->fichier;
            fs.line = it->ligne;
            if (it->fn && it->regs) {
                std::map<std::string, DapVarSnapshot> uniq;
                for (const auto& kv : it->fn->regNames) {
                    int r = kv.first;
                    if (r >= 0 && static_cast<size_t>(r) < it->regs->size()) {
                        HxVal v = (*it->regs)[static_cast<size_t>(r)];
                        auto cit = it->fn->regIsCell.find(r);
                        if (cit != it->fn->regIsCell.end() && cit->second && v.kind == HX_CELL && v.as.obj) {
                            v = static_cast<HxCell*>(v.as.obj)->val;
                        }
                        uniq[kv.second] = {kv.second, hx_val_to_string(v, true), hx_type_name(v)};
                    }
                }
                for (auto& kv : uniq) fs.locals.push_back(std::move(kv.second));
            }
            frames_.push_back(std::move(fs));
        }

        if (rt && ir_) {
            if (auto* gs = hx_gs(rt)) {
                std::map<std::string, DapVarSnapshot> guniq;
                for (const auto& kv : ir_->globalNames) {
                    if (kv.first.rfind("__", 0) == 0) continue;
                    if (kv.second >= 0 && static_cast<size_t>(kv.second) < gs->globals.size()) {
                        const HxVal& v = gs->globals[static_cast<size_t>(kv.second)];
                        guniq[kv.first] = {kv.first, hx_val_to_string(v, true), hx_type_name(v)};
                    }
                }
                for (auto& kv : guniq) globals_.push_back(std::move(kv.second));
            }
        }
    }

    void startVm() {
        if (!ir_ || vmStarted_) return;
        vmStarted_ = true;

        hook_.shouldStop = [this]() { return stopRequested_.load(); };
        hook_.onException = [this](HxRuntimeAPI* rt, const std::vector<VMFrameView>& stack, const std::string& msg) {
            if (!breakOnExceptions_) return;
            std::unique_lock<std::mutex> lk(dbgMtx_);
            lastExceptionMsg_ = msg;
            captureState(rt, stack);
            paused_ = true;
            DJson body = DJson::object();
            body.obj["reason"] = DJson::text("exception");
            body.obj["description"] = DJson::text(msg);
            body.obj["threadId"] = DJson::number(1);
            body.obj["allThreadsStopped"] = DJson::boolean(true);
            sendEvent("stopped", std::move(body));
            dbgCv_.wait(lk, [this]() { return !paused_ || stopRequested_.load(); });
        };
        hook_.onLine = [this](HxRuntimeAPI* rt, const std::vector<VMFrameView>& stack,
                              const std::string& fichier, int ligne) {
            if (stopRequested_.load()) return;
            std::unique_lock<std::mutex> lk(dbgMtx_);
            std::string fkey = normalizeFileKey(fichier);
            bool hitBp = false;
            auto it = breakpoints_.find(fkey);
            if (it != breakpoints_.end() && it->second.count(ligne)) hitBp = true;

            bool shouldPause = false;
            std::string reason = "step";
            if (stopOnEntry_ && !entryStopped_) {
                shouldPause = true;
                entryStopped_ = true;
                reason = "entry";
            } else if (hitBp) {
                shouldPause = true;
                reason = "breakpoint";
            } else if (pauseRequested_) {
                shouldPause = true;
                pauseRequested_ = false;
                reason = "pause";
            } else if (stepMode_ == StepMode::StepIn) {
                shouldPause = true;
            } else if (stepMode_ == StepMode::StepOver && static_cast<int>(stack.size()) <= stepDepth_) {
                shouldPause = true;
            } else if (stepMode_ == StepMode::StepOut && static_cast<int>(stack.size()) < stepDepth_) {
                shouldPause = true;
            }

            if (shouldPause) {
                captureState(rt, stack);
                paused_ = true;
                DJson body = DJson::object();
                body.obj["reason"] = DJson::text(reason);
                body.obj["threadId"] = DJson::number(1);
                body.obj["allThreadsStopped"] = DJson::boolean(true);
                sendEvent("stopped", std::move(body));
                dbgCv_.wait(lk, [this]() { return !paused_ || stopRequested_.load(); });
            }
        };

        vmThread_ = std::thread([this]() {
            IRVirtualMachine vm(*ir_, &hook_);
            int code = vm.executer(progArgs_);
            {
                DJson exBody = DJson::object();
                exBody.obj["exitCode"] = DJson::number(code);
                sendEvent("exited", std::move(exBody));
                sendEvent("terminated");
            }
        });
    }

    void stopVm() {
        stopRequested_.store(true);
        {
            std::lock_guard<std::mutex> lk(dbgMtx_);
            paused_ = false;
        }
        dbgCv_.notify_all();
        if (vmThread_.joinable()) vmThread_.join();
    }

    int run() {
        DJson req;
        while (readMessage(req)) {
            std::string cmd = req.get("command") ? req.get("command")->asStr() : "";
            int reqSeq = req.get("seq") ? req.get("seq")->asInt() : 0;
            const DJson* args = req.get("arguments");

            if (cmd == "initialize") {
                DJson caps = DJson::object();
                caps.obj["supportsConfigurationDoneRequest"] = DJson::boolean(true);
                caps.obj["supportsEvaluateForHovers"] = DJson::boolean(true);
                caps.obj["supportsExceptionInfoRequest"] = DJson::boolean(true);
                caps.obj["supportsTerminateRequest"] = DJson::boolean(true);
                sendResponse(reqSeq, cmd, true, std::move(caps));
                sendEvent("initialized");
            } else if (cmd == "launch") {
                std::string prog = (args && args->get("program")) ? args->get("program")->asStr() : "";
                stopOnEntry_ = (args && args->get("stopOnEntry")) ? args->get("stopOnEntry")->asBool(false) : false;
                progArgs_.clear();
                progArgs_.push_back(prog);
                if (args && args->get("args") && args->get("args")->kind == DJson::Arr) {
                    for (const auto& a : args->get("args")->arr) progArgs_.push_back(a.asStr());
                }

                DiagnosticList diags;
                ModuleResolver resolver;
                std::vector<LoadedModule> mods;
                if (!resolver.chargerGraphe(fs::u8path(prog), mods, diags) || diags.contientErreurs()) {
                    std::string err = diags.tous().empty() ? "Échec de chargement." : diags.tous().front().message;
                    sendResponse(reqSeq, cmd, false, DJson::object(), err);
                    continue;
                }
                SemanticAnalyzer sema;
                SemaResult sr = sema.analyserModules(mods);
                if (sr.diags.contientErreurs()) {
                    sendResponse(reqSeq, cmd, false, DJson::object(), sr.diags.tous().front().message);
                    continue;
                }
                IRBuilder builder;
                ir_ = std::make_unique<IRModule>(builder.construire(mods));
                sendResponse(reqSeq, cmd, true);
            } else if (cmd == "setBreakpoints") {
                std::string srcPath;
                if (args && args->get("source") && args->get("source")->get("path")) {
                    srcPath = args->get("source")->get("path")->asStr();
                }
                std::string fkey = normalizeFileKey(srcPath);
                DJson bpArr = DJson::array();
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    breakpoints_[fkey].clear();
                    if (args && args->get("breakpoints") && args->get("breakpoints")->kind == DJson::Arr) {
                        for (const auto& bp : args->get("breakpoints")->arr) {
                            int ln = bp.get("line") ? bp.get("line")->asInt(1) : 1;
                            breakpoints_[fkey].insert(ln);
                            DJson r = DJson::object();
                            r.obj["verified"] = DJson::boolean(true);
                            r.obj["line"] = DJson::number(ln);
                            bpArr.arr.push_back(std::move(r));
                        }
                    }
                }
                DJson body = DJson::object();
                body.obj["breakpoints"] = std::move(bpArr);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "setExceptionBreakpoints") {
                breakOnExceptions_ = false;
                if (args && args->get("filters") && args->get("filters")->kind == DJson::Arr && !args->get("filters")->arr.empty()) {
                    breakOnExceptions_ = true;
                }
                sendResponse(reqSeq, cmd, true);
            } else if (cmd == "configurationDone") {
                sendResponse(reqSeq, cmd, true);
                startVm();
            } else if (cmd == "threads") {
                DJson t = DJson::object();
                t.obj["id"] = DJson::number(1);
                t.obj["name"] = DJson::text("Fil principal HEXAL");
                DJson arr = DJson::array();
                arr.arr.push_back(std::move(t));
                DJson body = DJson::object();
                body.obj["threads"] = std::move(arr);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "stackTrace") {
                DJson arr = DJson::array();
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    for (const auto& f : frames_) {
                        DJson sf = DJson::object();
                        sf.obj["id"] = DJson::number(f.id);
                        sf.obj["name"] = DJson::text(f.name);
                        sf.obj["line"] = DJson::number(f.line);
                        sf.obj["column"] = DJson::number(1);
                        DJson src = DJson::object();
                        src.obj["name"] = DJson::text(fs::u8path(f.sourcePath).filename().string());
                        src.obj["path"] = DJson::text(f.sourcePath);
                        sf.obj["source"] = std::move(src);
                        arr.arr.push_back(std::move(sf));
                    }
                }
                DJson body = DJson::object();
                body.obj["totalFrames"] = DJson::number(static_cast<double>(arr.arr.size()));
                body.obj["stackFrames"] = std::move(arr);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "scopes") {
                int fid = (args && args->get("frameId")) ? args->get("frameId")->asInt(1) : 1;
                DJson arr = DJson::array();
                DJson loc = DJson::object();
                loc.obj["name"] = DJson::text("Variables locales");
                loc.obj["variablesReference"] = DJson::number(fid * 2 + 1);
                loc.obj["expensive"] = DJson::boolean(false);
                arr.arr.push_back(std::move(loc));
                DJson glb = DJson::object();
                glb.obj["name"] = DJson::text("Variables globales");
                glb.obj["variablesReference"] = DJson::number(fid * 2 + 2);
                glb.obj["expensive"] = DJson::boolean(false);
                arr.arr.push_back(std::move(glb));
                DJson body = DJson::object();
                body.obj["scopes"] = std::move(arr);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "variables") {
                int vref = (args && args->get("variablesReference")) ? args->get("variablesReference")->asInt(0) : 0;
                DJson arr = DJson::array();
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    if (vref % 2 == 1) {
                        int fid = (vref - 1) / 2;
                        for (const auto& f : frames_) {
                            if (f.id == fid) {
                                for (const auto& v : f.locals) {
                                    DJson jv = DJson::object();
                                    jv.obj["name"] = DJson::text(v.name);
                                    jv.obj["value"] = DJson::text(v.value);
                                    jv.obj["type"] = DJson::text(v.type);
                                    jv.obj["variablesReference"] = DJson::number(0);
                                    arr.arr.push_back(std::move(jv));
                                }
                            }
                        }
                    } else {
                        for (const auto& v : globals_) {
                            DJson jv = DJson::object();
                            jv.obj["name"] = DJson::text(v.name);
                            jv.obj["value"] = DJson::text(v.value);
                            jv.obj["type"] = DJson::text(v.type);
                            jv.obj["variablesReference"] = DJson::number(0);
                            arr.arr.push_back(std::move(jv));
                        }
                    }
                }
                DJson body = DJson::object();
                body.obj["variables"] = std::move(arr);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "evaluate") {
                std::string expr = (args && args->get("expression")) ? args->get("expression")->asStr() : "";
                int fid = (args && args->get("frameId")) ? args->get("frameId")->asInt(1) : 1;
                std::string val = "<indisponible>";
                std::string typ = "inconnu";
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    bool found = false;
                    for (const auto& f : frames_) {
                        if (f.id == fid) {
                            for (const auto& v : f.locals) {
                                if (v.name == expr) { val = v.value; typ = v.type; found = true; break; }
                            }
                        }
                    }
                    if (!found) {
                        for (const auto& v : globals_) {
                            if (v.name == expr) { val = v.value; typ = v.type; found = true; break; }
                        }
                    }
                }
                DJson body = DJson::object();
                body.obj["result"] = DJson::text(val);
                body.obj["type"] = DJson::text(typ);
                body.obj["variablesReference"] = DJson::number(0);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "continue") {
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    stepMode_ = StepMode::Continue;
                    paused_ = false;
                }
                dbgCv_.notify_all();
                DJson body = DJson::object();
                body.obj["allThreadsContinued"] = DJson::boolean(true);
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "next") {
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    stepMode_ = StepMode::StepOver;
                    stepDepth_ = static_cast<int>(frames_.size());
                    paused_ = false;
                }
                dbgCv_.notify_all();
                sendResponse(reqSeq, cmd, true);
            } else if (cmd == "stepIn") {
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    stepMode_ = StepMode::StepIn;
                    paused_ = false;
                }
                dbgCv_.notify_all();
                sendResponse(reqSeq, cmd, true);
            } else if (cmd == "stepOut") {
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    stepMode_ = StepMode::StepOut;
                    stepDepth_ = static_cast<int>(frames_.size());
                    paused_ = false;
                }
                dbgCv_.notify_all();
                sendResponse(reqSeq, cmd, true);
            } else if (cmd == "pause") {
                {
                    std::lock_guard<std::mutex> lk(dbgMtx_);
                    pauseRequested_ = true;
                }
                sendResponse(reqSeq, cmd, true);
            } else if (cmd == "exceptionInfo") {
                DJson body = DJson::object();
                body.obj["exceptionId"] = DJson::text("ErreurHEXAL");
                body.obj["description"] = DJson::text(lastExceptionMsg_);
                body.obj["breakMode"] = DJson::text("always");
                sendResponse(reqSeq, cmd, true, std::move(body));
            } else if (cmd == "disconnect" || cmd == "terminate") {
                stopVm();
                sendResponse(reqSeq, cmd, true);
                break;
            } else {
                sendResponse(reqSeq, cmd, true);
            }
        }
        stopVm();
        return 0;
    }

private:
    int outFd_;
    std::atomic<int> seq_{1};
    std::mutex ioMtx_;

    std::unique_ptr<IRModule> ir_;
    std::vector<std::string> progArgs_;
    VMDebugHook hook_;
    std::thread vmThread_;
    bool vmStarted_ = false;
    std::atomic<bool> stopRequested_{false};

    std::mutex dbgMtx_;
    std::condition_variable dbgCv_;
    bool paused_ = false;
    bool stopOnEntry_ = false;
    bool entryStopped_ = false;
    bool pauseRequested_ = false;
    bool breakOnExceptions_ = false;
    StepMode stepMode_ = StepMode::Continue;
    int stepDepth_ = 0;
    std::string lastExceptionMsg_;

    std::unordered_map<std::string, std::set<int>> breakpoints_;
    std::vector<DapFrameSnapshot> frames_;
    std::vector<DapVarSnapshot> globals_;
};

} // namespace

int runDapServer() {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    int dapOutFd = _dup(1);
    _dup2(2, 1); // Route debuggee stdout to stderr so DAP JSON-RPC stream stays 100% clean!
#else
    int dapOutFd = dup(1);
    dup2(2, 1);
#endif
    DapSession session(dapOutFd);
    int rc = session.run();
#ifdef _WIN32
    _close(dapOutFd);
#else
    close(dapOutFd);
#endif
    return rc;
}

} // namespace hexal
