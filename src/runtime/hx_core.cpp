#include "runtime/hx_internal.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>

// ============================================================================
// ARC Memory Management & Live Instrumentation (HEXAL 3.1.0)
// ============================================================================

static std::atomic<int64_t> g_hx_mem_allocs{0};
static std::atomic<int64_t> g_hx_mem_frees{0};
static std::atomic<int64_t> g_hx_mem_active{0};
static std::atomic<int64_t> g_hx_mem_peak{0};

void hx_mem_on_alloc() {
    g_hx_mem_allocs.fetch_add(1, std::memory_order_relaxed);
    int64_t cur = g_hx_mem_active.fetch_add(1, std::memory_order_relaxed) + 1;
    int64_t prev = g_hx_mem_peak.load(std::memory_order_relaxed);
    while (cur > prev && !g_hx_mem_peak.compare_exchange_weak(prev, cur, std::memory_order_relaxed)) {}
}

void hx_mem_on_free() {
    g_hx_mem_frees.fetch_add(1, std::memory_order_relaxed);
    g_hx_mem_active.fetch_sub(1, std::memory_order_relaxed);
}

void hx_mem_reset_stats() {
    g_hx_mem_allocs.store(0, std::memory_order_relaxed);
    g_hx_mem_frees.store(0, std::memory_order_relaxed);
    g_hx_mem_active.store(0, std::memory_order_relaxed);
    g_hx_mem_peak.store(0, std::memory_order_relaxed);
}

void hx_mem_get_stats(int64_t* allocs, int64_t* frees, int64_t* active, int64_t* peak) {
    if (allocs) *allocs = g_hx_mem_allocs.load(std::memory_order_relaxed);
    if (frees)  *frees  = g_hx_mem_frees.load(std::memory_order_relaxed);
    if (active) *active = g_hx_mem_active.load(std::memory_order_relaxed);
    if (peak)   *peak   = g_hx_mem_peak.load(std::memory_order_relaxed);
}

// ============================================================================
// Deterministic ARC Cycle Collector (Bacon-Rajan Trial-Deletion on Containers)
// ============================================================================

static std::mutex g_gc_mtx;
static HxObjHeader* g_gc_head = nullptr;
static HxObjHeader* g_gc_tail = nullptr;

void hx_gc_track(HxObjHeader* o) {
    if (!o) return;
    std::lock_guard<std::mutex> lk(g_gc_mtx);
    o->gc_prev = g_gc_tail;
    o->gc_next = nullptr;
    if (g_gc_tail) g_gc_tail->gc_next = o;
    else g_gc_head = o;
    g_gc_tail = o;
    o->gc_tracked = true;
}

void hx_gc_untrack(HxObjHeader* o) {
    if (!o) return;
    std::lock_guard<std::mutex> lk(g_gc_mtx);
    if (!o->gc_tracked) return;
    if (o->gc_prev) o->gc_prev->gc_next = o->gc_next;
    else g_gc_head = o->gc_next;
    if (o->gc_next) o->gc_next->gc_prev = o->gc_prev;
    else g_gc_tail = o->gc_prev;
    o->gc_prev = nullptr;
    o->gc_next = nullptr;
    o->gc_tracked = false;
}

template <typename Fn>
static void hx_gc_visit_children(HxObjHeader* o, Fn&& fn) {
    if (!o) return;
    switch (o->kind) {
        case HX_LISTE: {
            auto* l = static_cast<HxList*>(o);
            for (const auto& v : l->items) fn(v);
            break;
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(o);
            for (const auto& kv : d->entries) { fn(kv.first); fn(kv.second); }
            break;
        }
        case HX_TUPLE: {
            auto* t = static_cast<HxTuple*>(o);
            for (const auto& v : t->items) fn(v);
            break;
        }
        case HX_ENSEMBLE: {
            auto* s = static_cast<HxSet*>(o);
            for (const auto& v : s->items) fn(v);
            break;
        }
        case HX_FONCTION: {
            auto* cl = static_cast<HxClosure*>(o);
            for (const auto& v : cl->captures) fn(v);
            fn(cl->bound_self);
            break;
        }
        case HX_OBJET: {
            auto* ob = static_cast<HxObject*>(o);
            for (const auto& kv : ob->fields) fn(kv.second);
            break;
        }
        case HX_ENUM: {
            auto* e = static_cast<HxEnumVal*>(o);
            for (const auto& v : e->payload) fn(v);
            break;
        }
        case HX_CELL: {
            auto* c = static_cast<HxCell*>(o);
            fn(c->val);
            break;
        }
        case HX_CANAL: {
            auto* ch = static_cast<HxChannelObj*>(o);
            std::lock_guard<std::mutex> lk(ch->mtx);
            for (const auto& v : ch->queue) fn(v);
            break;
        }
        case HX_TACHE: {
            auto* t = static_cast<HxTask*>(o);
            std::lock_guard<std::mutex> lk(t->mtx);
            fn(t->result);
            fn(t->error);
            for (const auto& v : t->callbacks) fn(v);
            break;
        }
        default:
            break;
    }
}

static void hx_gc_clear_children(HxObjHeader* o) {
    if (!o) return;
    switch (o->kind) {
        case HX_LISTE: {
            auto* l = static_cast<HxList*>(o);
            auto items = std::move(l->items);
            l->items.clear();
            for (auto& v : items) hx_release_val(v);
            break;
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(o);
            auto entries = std::move(d->entries);
            d->entries.clear();
            for (auto& kv : entries) { hx_release_val(kv.first); hx_release_val(kv.second); }
            break;
        }
        case HX_TUPLE: {
            auto* t = static_cast<HxTuple*>(o);
            auto items = std::move(t->items);
            t->items.clear();
            for (auto& v : items) hx_release_val(v);
            break;
        }
        case HX_ENSEMBLE: {
            auto* s = static_cast<HxSet*>(o);
            auto items = std::move(s->items);
            s->items.clear();
            for (auto& v : items) hx_release_val(v);
            break;
        }
        case HX_FONCTION: {
            auto* cl = static_cast<HxClosure*>(o);
            auto caps = std::move(cl->captures);
            cl->captures.clear();
            HxVal bs = cl->bound_self;
            cl->bound_self = hx_nul();
            cl->native_fn = nullptr;
            for (auto& v : caps) hx_release_val(v);
            hx_release_val(bs);
            break;
        }
        case HX_OBJET: {
            auto* ob = static_cast<HxObject*>(o);
            auto fields = std::move(ob->fields);
            ob->fields.clear();
            ob->field_order.clear();
            for (auto& kv : fields) hx_release_val(kv.second);
            break;
        }
        case HX_ENUM: {
            auto* e = static_cast<HxEnumVal*>(o);
            auto pay = std::move(e->payload);
            e->payload.clear();
            for (auto& v : pay) hx_release_val(v);
            break;
        }
        case HX_CELL: {
            auto* c = static_cast<HxCell*>(o);
            HxVal old = c->val;
            c->val = hx_nul();
            hx_release_val(old);
            break;
        }
        case HX_CANAL: {
            auto* ch = static_cast<HxChannelObj*>(o);
            std::deque<HxVal> q;
            {
                std::lock_guard<std::mutex> lk(ch->mtx);
                q = std::move(ch->queue);
                ch->queue.clear();
            }
            for (auto& v : q) hx_release_val(v);
            break;
        }
        case HX_TACHE: {
            auto* t = static_cast<HxTask*>(o);
            HxVal r = hx_nul(), e = hx_nul();
            std::vector<HxVal> cbs;
            {
                std::lock_guard<std::mutex> lk(t->mtx);
                r = t->result; t->result = hx_nul();
                e = t->error; t->error = hx_nul();
                cbs = std::move(t->callbacks); t->callbacks.clear();
            }
            hx_release_val(r);
            hx_release_val(e);
            for (auto& v : cbs) hx_release_val(v);
            break;
        }
        default:
            break;
    }
}

int64_t hx_collect_cycles() {
    std::vector<HxObjHeader*> garbage;
    {
        std::lock_guard<std::mutex> lk(g_gc_mtx);
        std::vector<HxObjHeader*> nodes;
        for (HxObjHeader* cur = g_gc_head; cur != nullptr; cur = cur->gc_next) {
            int64_t rc = cur->refcount.load(std::memory_order_acquire);
            if (rc > 0) {
                cur->gc_refs = rc;
                cur->gc_state = 1; // 1 = candidate in this pass
                if (cur->kind == HX_TACHE) {
                    auto* t = static_cast<HxTask*>(cur);
                    std::lock_guard<std::mutex> tlk(t->mtx);
                    if (!t->finished) cur->gc_refs += 1; // never collect an active running task
                }
                nodes.push_back(cur);
            }
        }
        if (nodes.empty()) return 0;

        // Phase 1: trial-subtract internal container-to-container references
        for (HxObjHeader* u : nodes) {
            hx_gc_visit_children(u, [](const HxVal& c) {
                if (c.flags && c.as.obj && c.as.obj->gc_tracked && c.as.obj->gc_state == 1) {
                    c.as.obj->gc_refs -= 1;
                }
            });
        }

        // Phase 2: BFS mark all nodes reachable from external roots (gc_refs > 0)
        std::vector<HxObjHeader*> worklist;
        worklist.reserve(nodes.size());
        for (HxObjHeader* u : nodes) {
            if (u->gc_refs > 0) {
                u->gc_state = 2; // 2 = live
                worklist.push_back(u);
            }
        }
        for (size_t i = 0; i < worklist.size(); ++i) {
            hx_gc_visit_children(worklist[i], [&](const HxVal& c) {
                if (c.flags && c.as.obj && c.as.obj->gc_tracked && c.as.obj->gc_state == 1) {
                    c.as.obj->gc_state = 2;
                    worklist.push_back(c.as.obj);
                }
            });
        }

        // Phase 3: collect unreachable cyclic garbage and pin refcount before releasing lock
        for (HxObjHeader* u : nodes) {
            if (u->gc_state == 1) {
                u->refcount.fetch_add(1, std::memory_order_acq_rel);
                garbage.push_back(u);
            }
            u->gc_state = 0;
        }
    }

    if (garbage.empty()) return 0;

    // Clear all outgoing edges from cyclic garbage (breaks every cycle cleanly!)
    for (HxObjHeader* u : garbage) {
        hx_gc_clear_children(u);
    }
    // Unpin each garbage node; when its refcount hits 0 it deletes cleanly
    int64_t freed = static_cast<int64_t>(garbage.size());
    for (HxObjHeader* u : garbage) {
        if (u->refcount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete u;
        }
    }
    return freed;
}

HxGuard::~HxGuard() { hx_release_val(v); }

void hx_retain_val(const HxVal& v) {
    if (v.flags && v.as.obj) {
        v.as.obj->refcount.fetch_add(1, std::memory_order_relaxed);
    }
}

void hx_release_val(HxVal& v) {
    if (v.flags && v.as.obj) {
        HxObjHeader* o = v.as.obj;
        v.kind = HX_NUL;
        v.flags = 0;
        v.as.bits = 0;
        if (o->refcount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete o;
        }
    } else {
        v.kind = HX_NUL;
        v.flags = 0;
        v.as.bits = 0;
    }
}

HxVal hx_assign_out(HxVal* out, HxVal v) {
    if (!out) {
        hx_release_val(v);
        return hx_nul();
    }
    HxVal old = *out;
    *out = v;
    hx_release_val(old);
    return *out;
}

// ============================================================================
// Formatting, Truthiness, Equality, Comparison
// ============================================================================

std::string hx_type_name(const HxVal& v) {
    switch (v.kind) {
        case HX_NUL:      return "nul";
        case HX_BOOL:     return "booleen";
        case HX_ENTIER:   return "entier";
        case HX_DECIMAL:  return "decimal";
        case HX_TEXTE:    return "texte";
        case HX_LISTE:    return "liste";
        case HX_DICO:     return "dictionnaire";
        case HX_TUPLE:    return "tuple";
        case HX_ENSEMBLE: return "ensemble";
        case HX_FONCTION: return "fonction";
        case HX_OBJET: {
            auto* o = static_cast<HxObject*>(v.as.obj);
            return o ? (o->is_module ? "module" : o->class_name) : "objet";
        }
        case HX_ENUM: {
            auto* e = static_cast<HxEnumVal*>(v.as.obj);
            return e ? e->enum_name : "enumeration";
        }
        case HX_ERREUR: {
            auto* er = static_cast<HxError*>(v.as.obj);
            return er ? er->err_type : "Erreur";
        }
        case HX_TACHE:    return "tache";
        case HX_VERROU:   return "verrou";
        case HX_CANAL:    return "canal";
        case HX_SERVEUR:  return "serveur_http";
        case HX_KWARGS:   return "arguments_nommes";
        case HX_HANDLE: {
            auto* h = static_cast<HxHandleObj*>(v.as.obj);
            return h ? h->type_tag : "handle";
        }
        default:          return "inconnu";
    }
}

static std::string format_double(double d) {
    if (std::isnan(d)) return "NaN";
    if (std::isinf(d)) return d < 0 ? "-Infini" : "Infini";
    std::ostringstream oss;
    oss << std::setprecision(15) << d;
    return oss.str();
}

std::string hx_val_to_string(const HxVal& v, bool repr) {
    switch (v.kind) {
        case HX_NUL: return "nul";
        case HX_BOOL: return v.as.i ? "vrai" : "faux";
        case HX_ENTIER: return std::to_string(v.as.i);
        case HX_DECIMAL: return format_double(v.as.f);
        case HX_TEXTE: {
            auto* s = static_cast<HxString*>(v.as.obj);
            if (!repr) return s->data;
            std::string r = "\"";
            for (char c : s->data) {
                if (c == '\\') r += "\\\\";
                else if (c == '"') r += "\\\"";
                else if (c == '\n') r += "\\n";
                else if (c == '\t') r += "\\t";
                else r += c;
            }
            return r + "\"";
        }
        case HX_LISTE: {
            auto* l = static_cast<HxList*>(v.as.obj);
            std::string r = "[";
            for (size_t i = 0; i < l->items.size(); ++i) {
                if (i) r += ", ";
                r += hx_val_to_string(l->items[i], false);
            }
            return r + "]";
        }
        case HX_TUPLE: {
            auto* t = static_cast<HxTuple*>(v.as.obj);
            std::string r = "(";
            for (size_t i = 0; i < t->items.size(); ++i) {
                if (i) r += ", ";
                r += hx_val_to_string(t->items[i], false);
            }
            if (t->items.size() == 1) r += ",";
            return r + ")";
        }
        case HX_ENSEMBLE: {
            auto* s = static_cast<HxSet*>(v.as.obj);
            std::string r = "#{";
            for (size_t i = 0; i < s->items.size(); ++i) {
                if (i) r += ", ";
                r += hx_val_to_string(s->items[i], false);
            }
            return r + "}";
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(v.as.obj);
            std::string r = "{";
            for (size_t i = 0; i < d->entries.size(); ++i) {
                if (i) r += ", ";
                r += hx_val_to_string(d->entries[i].first, true);
                r += ": ";
                r += hx_val_to_string(d->entries[i].second, true);
            }
            return r + "}";
        }
        case HX_FONCTION: {
            auto* cl = static_cast<HxClosure*>(v.as.obj);
            return "<fonction " + (cl->name.empty() ? "anonyme" : cl->name) + ">";
        }
        case HX_OBJET: {
            auto* o = static_cast<HxObject*>(v.as.obj);
            if (o->is_module) return "<module " + o->class_name + ">";
            std::string r = o->class_name + "(";
            size_t idx = 0;
            for (const auto& fname : o->field_order) {
                auto it = o->fields.find(fname);
                if (it == o->fields.end()) continue;
                if (idx++) r += ", ";
                r += fname + "=" + hx_val_to_string(it->second, true);
            }
            if (o->field_order.empty()) {
                for (const auto& kv : o->fields) {
                    if (idx++) r += ", ";
                    r += kv.first + "=" + hx_val_to_string(kv.second, true);
                }
            }
            return r + ")";
        }
        case HX_ENUM: {
            auto* e = static_cast<HxEnumVal*>(v.as.obj);
            std::string r = e->enum_name + "." + e->variant_name;
            if (!e->payload.empty()) {
                r += "(";
                for (size_t i = 0; i < e->payload.size(); ++i) {
                    if (i) r += ", ";
                    r += hx_val_to_string(e->payload[i], true);
                }
                r += ")";
            }
            return r;
        }
        case HX_ERREUR: {
            auto* er = static_cast<HxError*>(v.as.obj);
            return er->err_type + ": " + er->message;
        }
        case HX_TACHE: return "<tache>";
        case HX_VERROU: return "<verrou>";
        case HX_CANAL: return "<canal>";
        case HX_SERVEUR: return "<serveur_http>";
        case HX_HANDLE: {
            auto* h = static_cast<HxHandleObj*>(v.as.obj);
            return "<" + (h ? h->type_tag : "handle") + ">";
        }
        default: return "<inconnu>";
    }
}

bool hx_val_is_truthy(const HxVal& v) {
    switch (v.kind) {
        case HX_NUL:      return false;
        case HX_BOOL:     return v.as.i != 0;
        case HX_ENTIER:   return v.as.i != 0;
        case HX_DECIMAL:  return v.as.f != 0.0 && !std::isnan(v.as.f);
        case HX_TEXTE:    return !static_cast<HxString*>(v.as.obj)->data.empty();
        case HX_LISTE:    return !static_cast<HxList*>(v.as.obj)->items.empty();
        case HX_DICO:     return !static_cast<HxDict*>(v.as.obj)->entries.empty();
        case HX_TUPLE:    return !static_cast<HxTuple*>(v.as.obj)->items.empty();
        case HX_ENSEMBLE: return !static_cast<HxSet*>(v.as.obj)->items.empty();
        default:          return true;
    }
}

bool hx_val_as_number(const HxVal& v, double& out) {
    if (v.kind == HX_ENTIER) { out = static_cast<double>(v.as.i); return true; }
    if (v.kind == HX_DECIMAL) { out = v.as.f; return true; }
    return false;
}

bool hx_val_as_int(const HxVal& v, int64_t& out) {
    if (v.kind == HX_ENTIER) { out = v.as.i; return true; }
    if (v.kind == HX_DECIMAL) { out = static_cast<int64_t>(v.as.f); return true; }
    return false;
}

bool hx_val_equals(const HxVal& a, const HxVal& b) {
    if ((a.kind == HX_ENTIER || a.kind == HX_DECIMAL) &&
        (b.kind == HX_ENTIER || b.kind == HX_DECIMAL)) {
        if (a.kind == HX_ENTIER && b.kind == HX_ENTIER) return a.as.i == b.as.i;
        double da = a.kind == HX_ENTIER ? static_cast<double>(a.as.i) : a.as.f;
        double db = b.kind == HX_ENTIER ? static_cast<double>(b.as.i) : b.as.f;
        return da == db;
    }
    if (a.kind != b.kind) return false;
    switch (a.kind) {
        case HX_NUL: return true;
        case HX_BOOL: return a.as.i == b.as.i;
        case HX_TEXTE:
            return static_cast<HxString*>(a.as.obj)->data == static_cast<HxString*>(b.as.obj)->data;
        case HX_LISTE: {
            auto* la = static_cast<HxList*>(a.as.obj);
            auto* lb = static_cast<HxList*>(b.as.obj);
            if (la == lb) return true;
            if (la->items.size() != lb->items.size()) return false;
            for (size_t i = 0; i < la->items.size(); ++i)
                if (!hx_val_equals(la->items[i], lb->items[i])) return false;
            return true;
        }
        case HX_TUPLE: {
            auto* ta = static_cast<HxTuple*>(a.as.obj);
            auto* tb = static_cast<HxTuple*>(b.as.obj);
            if (ta->items.size() != tb->items.size()) return false;
            for (size_t i = 0; i < ta->items.size(); ++i)
                if (!hx_val_equals(ta->items[i], tb->items[i])) return false;
            return true;
        }
        case HX_ENSEMBLE: {
            auto* sa = static_cast<HxSet*>(a.as.obj);
            auto* sb = static_cast<HxSet*>(b.as.obj);
            if (sa->items.size() != sb->items.size()) return false;
            for (const auto& item : sa->items)
                if (!hx_set_has(sb, item)) return false;
            return true;
        }
        case HX_DICO: {
            auto* da = static_cast<HxDict*>(a.as.obj);
            auto* db = static_cast<HxDict*>(b.as.obj);
            if (da->entries.size() != db->entries.size()) return false;
            for (const auto& kv : da->entries) {
                HxVal other = hx_nul();
                if (!hx_dict_get(db, kv.first, other)) return false;
                bool eq = hx_val_equals(kv.second, other);
                hx_release_val(other);
                if (!eq) return false;
            }
            return true;
        }
        case HX_ENUM: {
            auto* ea = static_cast<HxEnumVal*>(a.as.obj);
            auto* eb = static_cast<HxEnumVal*>(b.as.obj);
            if (ea->enum_name != eb->enum_name || ea->variant_name != eb->variant_name) return false;
            if (ea->payload.size() != eb->payload.size()) return false;
            for (size_t i = 0; i < ea->payload.size(); ++i)
                if (!hx_val_equals(ea->payload[i], eb->payload[i])) return false;
            return true;
        }
        case HX_OBJET: {
            auto* oa = static_cast<HxObject*>(a.as.obj);
            auto* ob = static_cast<HxObject*>(b.as.obj);
            if (oa == ob) return true;
            if (oa->class_name != ob->class_name || oa->fields.size() != ob->fields.size()) return false;
            for (const auto& kv : oa->fields) {
                auto it = ob->fields.find(kv.first);
                if (it == ob->fields.end() || !hx_val_equals(kv.second, it->second)) return false;
            }
            return true;
        }
        default:
            return a.as.obj == b.as.obj;
    }
}

int hx_val_compare(HxRuntimeAPI* rt, const HxVal& a, const HxVal& b) {
    if (a.kind == HX_ENTIER && b.kind == HX_ENTIER) {
        return a.as.i < b.as.i ? -1 : (a.as.i > b.as.i ? 1 : 0);
    }
    double da = 0, db = 0;
    if (hx_val_as_number(a, da) && hx_val_as_number(b, db)) {
        return da < db ? -1 : (da > db ? 1 : 0);
    }
    if (a.kind == HX_TEXTE && b.kind == HX_TEXTE) {
        int c = static_cast<HxString*>(a.as.obj)->data.compare(static_cast<HxString*>(b.as.obj)->data);
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    if (a.kind == HX_BOOL && b.kind == HX_BOOL) {
        return a.as.i < b.as.i ? -1 : (a.as.i > b.as.i ? 1 : 0);
    }
    hx_raise(rt, "ErreurType", "Impossible de comparer " + hx_type_name(a) + " et " + hx_type_name(b) + ".");
    return 0;
}

// ============================================================================
// Dict & Set Helpers
// ============================================================================

void hx_dict_set(HxDict* d, const HxVal& key, const HxVal& val) {
    for (auto& kv : d->entries) {
        if (hx_val_equals(kv.first, key)) {
            hx_retain_val(val);
            hx_release_val(kv.second);
            kv.second = val;
            return;
        }
    }
    HxVal k = key;
    HxVal v = val;
    hx_retain_val(k);
    hx_retain_val(v);
    d->entries.emplace_back(k, v);
}

bool hx_dict_get(const HxDict* d, const HxVal& key, HxVal& out) {
    for (const auto& kv : d->entries) {
        if (hx_val_equals(kv.first, key)) {
            hx_retain_val(kv.second);
            out = kv.second;
            return true;
        }
    }
    return false;
}

bool hx_dict_del(HxDict* d, const HxVal& key) {
    for (auto it = d->entries.begin(); it != d->entries.end(); ++it) {
        if (hx_val_equals(it->first, key)) {
            hx_release_val(it->first);
            hx_release_val(it->second);
            d->entries.erase(it);
            return true;
        }
    }
    return false;
}

bool hx_dict_has(const HxDict* d, const HxVal& key) {
    for (const auto& kv : d->entries) {
        if (hx_val_equals(kv.first, key)) return true;
    }
    return false;
}

bool hx_set_has(const HxSet* s, const HxVal& v) {
    for (const auto& it : s->items) {
        if (hx_val_equals(it, v)) return true;
    }
    return false;
}

bool hx_set_add(HxSet* s, const HxVal& v) {
    if (hx_set_has(s, v)) return false;
    HxVal c = v;
    hx_retain_val(c);
    s->items.push_back(c);
    return true;
}

bool hx_set_del(HxSet* s, const HxVal& v) {
    for (auto it = s->items.begin(); it != s->items.end(); ++it) {
        if (hx_val_equals(*it, v)) {
            hx_release_val(*it);
            s->items.erase(it);
            return true;
        }
    }
    return false;
}

// ============================================================================
// Exceptions & Traceback
// ============================================================================

std::string hx_format_traceback(HxRuntimeAPI* rt) {
    auto* tc = hx_tc(rt);
    if (!tc || tc->frames.empty()) return "";
    std::ostringstream oss;
    oss << "Trace d'appels (du plus ancien au plus récent) :\n";
    for (const auto& f : tc->frames) {
        oss << "  Fichier \"" << (f.file_name.empty() ? "<programme>" : f.file_name)
            << "\", ligne " << f.line << ", dans " << (f.func_name.empty() ? "<principal>" : f.func_name) << "\n";
    }
    return oss.str();
}

void hx_raise(HxRuntimeAPI* rt, const std::string& err_type, const std::string& msg) {
    auto* tc = hx_tc(rt);
    auto* er = new HxError(err_type, msg);
    if (tc && !tc->frames.empty()) {
        er->file = tc->frames.back().file_name;
        er->line = tc->frames.back().line;
        er->trace = hx_format_traceback(rt);
    }
    HxVal ev = hx_make_obj_val(er);
    if (tc) {
        hx_release_val(tc->active_exception);
        tc->active_exception = ev;
    } else {
        hx_release_val(ev);
    }
    rt->has_exception = 1;
}

// ============================================================================
// Runtime API C-ABI implementations
// ============================================================================

static void rt_retain(const HxVal* v) {
    if (v) hx_retain_val(*v);
}

static void rt_release(HxVal* v) {
    if (v) hx_release_val(*v);
}

static void rt_copy_val(HxVal* dst, const HxVal* src) {
    if (!dst || !src) return;
    if (dst == src) return;
    HxVal s = *src;
    hx_retain_val(s);
    hx_release_val(*dst);
    *dst = s;
}

static void rt_make_str(HxRuntimeAPI*, const char* utf8, int64_t len, HxVal* out) {
    std::string s = (utf8 && len > 0) ? std::string(utf8, static_cast<size_t>(len))
                                      : (utf8 && len < 0 ? std::string(utf8) : std::string());
    hx_assign_out(out, hx_str_new(s));
}

static void rt_make_list(HxRuntimeAPI*, const HxVal* elems, int64_t count, HxVal* out) {
    auto* l = new HxList();
    if (count > 0 && elems) {
        l->items.reserve(static_cast<size_t>(count));
        for (int64_t i = 0; i < count; ++i) {
            HxVal v = elems[i];
            hx_retain_val(v);
            l->items.push_back(v);
        }
    }
    hx_assign_out(out, hx_make_obj_val(l));
}

static void rt_make_dict(HxRuntimeAPI*, const HxVal* pairs, int64_t pair_count, HxVal* out) {
    auto* d = new HxDict();
    if (pair_count > 0 && pairs) {
        for (int64_t i = 0; i < pair_count; ++i) {
            hx_dict_set(d, pairs[i * 2], pairs[i * 2 + 1]);
        }
    }
    hx_assign_out(out, hx_make_obj_val(d));
}

static void rt_make_kwargs(HxRuntimeAPI*, const HxVal* pairs, int64_t pair_count, HxVal* out) {
    auto* d = new HxDict();
    d->kind = HX_KWARGS;
    if (pair_count > 0 && pairs) {
        for (int64_t i = 0; i < pair_count; ++i) {
            hx_dict_set(d, pairs[i * 2], pairs[i * 2 + 1]);
        }
    }
    hx_assign_out(out, hx_make_obj_val(d));
}

static void rt_make_tuple(HxRuntimeAPI*, const HxVal* elems, int64_t count, HxVal* out) {
    auto* t = new HxTuple();
    if (count > 0 && elems) {
        t->items.reserve(static_cast<size_t>(count));
        for (int64_t i = 0; i < count; ++i) {
            HxVal v = elems[i];
            hx_retain_val(v);
            t->items.push_back(v);
        }
    }
    hx_assign_out(out, hx_make_obj_val(t));
}

static void rt_make_set(HxRuntimeAPI*, const HxVal* elems, int64_t count, HxVal* out) {
    auto* s = new HxSet();
    if (count > 0 && elems) {
        for (int64_t i = 0; i < count; ++i) {
            hx_set_add(s, elems[i]);
        }
    }
    hx_assign_out(out, hx_make_obj_val(s));
}

static void rt_make_closure(HxRuntimeAPI*, HxCompiledFn fn, const char* name, int64_t arity,
                            const HxVal* captures, int64_t cap_count, HxVal* out) {
    auto* cl = new HxClosure();
    cl->fn = fn;
    cl->name = name ? name : "";
    cl->arity = arity;
    if (cap_count > 0 && captures) {
        cl->captures.reserve(static_cast<size_t>(cap_count));
        for (int64_t i = 0; i < cap_count; ++i) {
            HxVal c = captures[i];
            hx_retain_val(c);
            cl->captures.push_back(c);
        }
    }
    hx_assign_out(out, hx_make_obj_val(cl));
}

static void rt_make_enum(HxRuntimeAPI*, const char* enum_name, const char* variant_name,
                         const HxVal* payload, int64_t payload_count, HxVal* out) {
    auto* e = new HxEnumVal(enum_name ? enum_name : "", variant_name ? variant_name : "");
    if (payload_count > 0 && payload) {
        for (int64_t i = 0; i < payload_count; ++i) {
            HxVal p = payload[i];
            hx_retain_val(p);
            e->payload.push_back(p);
        }
    }
    hx_assign_out(out, hx_make_obj_val(e));
}

static void init_class_fields_recursive(HxGlobalState* gs, const std::string& cname, HxObject* obj) {
    auto it = gs->classes.find(cname);
    if (it == gs->classes.end()) return;
    if (!it->second->parent.empty()) {
        init_class_fields_recursive(gs, it->second->parent, obj);
    }
    for (const auto& fd : it->second->field_defaults) {
        HxVal v = fd.second;
        hx_retain_val(v);
        auto old = obj->fields.find(fd.first);
        if (old != obj->fields.end()) {
            hx_release_val(old->second);
            old->second = v;
        } else {
            obj->fields[fd.first] = v;
            obj->field_order.push_back(fd.first);
        }
    }
}

static void rt_make_object(HxRuntimeAPI* rt, const char* class_name, HxVal* out) {
    auto* gs = hx_gs(rt);
    std::string cname = class_name ? class_name : "Objet";
    auto* obj = new HxObject(cname, false);
    {
        std::lock_guard<std::mutex> lk(gs->mtx);
        init_class_fields_recursive(gs, cname, obj);
    }
    hx_assign_out(out, hx_make_obj_val(obj));
}

static void rt_make_error(HxRuntimeAPI* rt, const char* err_type, const char* msg, HxVal* out) {
    auto* er = new HxError(err_type ? err_type : "Erreur", msg ? msg : "");
    auto* tc = hx_tc(rt);
    if (tc && !tc->frames.empty()) {
        er->file = tc->frames.back().file_name;
        er->line = tc->frames.back().line;
        er->trace = hx_format_traceback(rt);
    }
    hx_assign_out(out, hx_make_obj_val(er));
}

static void rt_make_cell(HxRuntimeAPI*, const HxVal* init, HxVal* out) {
    HxVal v = init ? *init : hx_nul();
    hx_assign_out(out, hx_make_obj_val(new HxCell(v)));
}

static void rt_global_get(HxRuntimeAPI* rt, int64_t idx, HxVal* out) {
    auto* gs = hx_gs(rt);
    std::lock_guard<std::mutex> lk(gs->mtx);
    if (idx < 0 || static_cast<size_t>(idx) >= gs->globals.size()) {
        hx_assign_out(out, hx_nul());
        return;
    }
    HxVal v = gs->globals[static_cast<size_t>(idx)];
    hx_retain_val(v);
    hx_assign_out(out, v);
}

static void rt_global_set(HxRuntimeAPI* rt, int64_t idx, const HxVal* val) {
    if (idx < 0 || !val) return;
    auto* gs = hx_gs(rt);
    std::lock_guard<std::mutex> lk(gs->mtx);
    if (static_cast<size_t>(idx) >= gs->globals.size()) {
        gs->globals.resize(static_cast<size_t>(idx) + 1, hx_nul());
    }
    HxVal v = *val;
    hx_retain_val(v);
    hx_release_val(gs->globals[static_cast<size_t>(idx)]);
    gs->globals[static_cast<size_t>(idx)] = v;
}

static void rt_capture_get(HxRuntimeAPI*, HxClosure* env, int64_t idx, HxVal* out) {
    if (!env || idx < 0 || static_cast<size_t>(idx) >= env->captures.size()) {
        hx_assign_out(out, hx_nul());
        return;
    }
    HxVal v = env->captures[static_cast<size_t>(idx)];
    hx_retain_val(v);
    hx_assign_out(out, v);
}

static void rt_capture_set(HxRuntimeAPI*, HxClosure* env, int64_t idx, const HxVal* val) {
    if (!env || !val || idx < 0 || static_cast<size_t>(idx) >= env->captures.size()) return;
    HxVal v = *val;
    hx_retain_val(v);
    hx_release_val(env->captures[static_cast<size_t>(idx)]);
    env->captures[static_cast<size_t>(idx)] = v;
}

static void rt_cell_get(HxRuntimeAPI*, const HxVal* cell, HxVal* out) {
    if (!cell || cell->kind != HX_CELL || !cell->as.obj) {
        hx_assign_out(out, hx_nul());
        return;
    }
    auto* c = static_cast<HxCell*>(cell->as.obj);
    HxVal v = c->val;
    hx_retain_val(v);
    hx_assign_out(out, v);
}

static void rt_cell_set(HxRuntimeAPI*, const HxVal* cell, const HxVal* val) {
    if (!cell || cell->kind != HX_CELL || !cell->as.obj || !val) return;
    auto* c = static_cast<HxCell*>(cell->as.obj);
    HxVal v = *val;
    hx_retain_val(v);
    hx_release_val(c->val);
    c->val = v;
}

// --- Operators ---

static void rt_op_add(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    if (a->kind == HX_ENTIER && b->kind == HX_ENTIER) {
        hx_assign_out(out, hx_int(a->as.i + b->as.i));
        return;
    }
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        hx_assign_out(out, hx_float(da + db));
        return;
    }
    if (a->kind == HX_TEXTE || b->kind == HX_TEXTE) {
        hx_assign_out(out, hx_str_new(hx_val_to_string(*a) + hx_val_to_string(*b)));
        return;
    }
    if (a->kind == HX_LISTE && b->kind == HX_LISTE) {
        auto* la = static_cast<HxList*>(a->as.obj);
        auto* lb = static_cast<HxList*>(b->as.obj);
        auto* res = new HxList();
        res->items.reserve(la->items.size() + lb->items.size());
        for (const auto& x : la->items) { HxVal c = x; hx_retain_val(c); res->items.push_back(c); }
        for (const auto& x : lb->items) { HxVal c = x; hx_retain_val(c); res->items.push_back(c); }
        hx_assign_out(out, hx_make_obj_val(res));
        return;
    }
    hx_raise(rt, "ErreurType", "Addition impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_sub(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    if (a->kind == HX_ENTIER && b->kind == HX_ENTIER) {
        hx_assign_out(out, hx_int(a->as.i - b->as.i));
        return;
    }
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        hx_assign_out(out, hx_float(da - db));
        return;
    }
    hx_raise(rt, "ErreurType", "Soustraction impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_mul(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    if (a->kind == HX_ENTIER && b->kind == HX_ENTIER) {
        hx_assign_out(out, hx_int(a->as.i * b->as.i));
        return;
    }
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        hx_assign_out(out, hx_float(da * db));
        return;
    }
    if ((a->kind == HX_TEXTE && b->kind == HX_ENTIER) || (b->kind == HX_TEXTE && a->kind == HX_ENTIER)) {
        const std::string& s = static_cast<HxString*>(a->kind == HX_TEXTE ? a->as.obj : b->as.obj)->data;
        int64_t n = a->kind == HX_ENTIER ? a->as.i : b->as.i;
        std::string r;
        if (n > 0) {
            r.reserve(s.size() * static_cast<size_t>(n));
            for (int64_t i = 0; i < n; ++i) r += s;
        }
        hx_assign_out(out, hx_str_new(r));
        return;
    }
    if ((a->kind == HX_LISTE && b->kind == HX_ENTIER) || (b->kind == HX_LISTE && a->kind == HX_ENTIER)) {
        auto* l = static_cast<HxList*>(a->kind == HX_LISTE ? a->as.obj : b->as.obj);
        int64_t n = a->kind == HX_ENTIER ? a->as.i : b->as.i;
        auto* res = new HxList();
        if (n > 0) {
            res->items.reserve(l->items.size() * static_cast<size_t>(n));
            for (int64_t i = 0; i < n; ++i) {
                for (const auto& x : l->items) { HxVal c = x; hx_retain_val(c); res->items.push_back(c); }
            }
        }
        hx_assign_out(out, hx_make_obj_val(res));
        return;
    }
    hx_raise(rt, "ErreurType", "Multiplication impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_div(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        if (db == 0.0) {
            hx_raise(rt, "ErreurDivisionZero", "Division par zéro.");
            return;
        }
        hx_assign_out(out, hx_float(da / db));
        return;
    }
    hx_raise(rt, "ErreurType", "Division impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_floordiv(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    if (a->kind == HX_ENTIER && b->kind == HX_ENTIER) {
        if (b->as.i == 0) {
            hx_raise(rt, "ErreurDivisionZero", "Division entière par zéro.");
            return;
        }
        int64_t q = a->as.i / b->as.i;
        int64_t r = a->as.i % b->as.i;
        if ((r != 0) && ((r < 0) != (b->as.i < 0))) --q;
        hx_assign_out(out, hx_int(q));
        return;
    }
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        if (db == 0.0) {
            hx_raise(rt, "ErreurDivisionZero", "Division entière par zéro.");
            return;
        }
        hx_assign_out(out, hx_int(static_cast<int64_t>(std::floor(da / db))));
        return;
    }
    hx_raise(rt, "ErreurType", "Division entière impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_mod(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    if (a->kind == HX_ENTIER && b->kind == HX_ENTIER) {
        if (b->as.i == 0) {
            hx_raise(rt, "ErreurDivisionZero", "Modulo par zéro.");
            return;
        }
        int64_t r = a->as.i % b->as.i;
        if ((r != 0) && ((r < 0) != (b->as.i < 0))) r += b->as.i;
        hx_assign_out(out, hx_int(r));
        return;
    }
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        if (db == 0.0) {
            hx_raise(rt, "ErreurDivisionZero", "Modulo par zéro.");
            return;
        }
        hx_assign_out(out, hx_float(std::fmod(da, db)));
        return;
    }
    hx_raise(rt, "ErreurType", "Modulo impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_pow(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    if (a->kind == HX_ENTIER && b->kind == HX_ENTIER && b->as.i >= 0 && b->as.i <= 62) {
        int64_t base = a->as.i;
        int64_t exp = b->as.i;
        int64_t res = 1;
        bool overflow = false;
        while (exp > 0) {
            if (exp & 1) {
                double check = static_cast<double>(res) * static_cast<double>(base);
                if (std::fabs(check) > 9e18) { overflow = true; break; }
                res *= base;
            }
            exp >>= 1;
            if (exp > 0) {
                double check = static_cast<double>(base) * static_cast<double>(base);
                if (std::fabs(check) > 9e18) { overflow = true; break; }
                base *= base;
            }
        }
        if (!overflow) {
            hx_assign_out(out, hx_int(res));
            return;
        }
    }
    double da = 0, db = 0;
    if (hx_val_as_number(*a, da) && hx_val_as_number(*b, db)) {
        hx_assign_out(out, hx_float(std::pow(da, db)));
        return;
    }
    hx_raise(rt, "ErreurType", "Puissance impossible entre " + hx_type_name(*a) + " et " + hx_type_name(*b) + ".");
}

static void rt_op_neg(HxRuntimeAPI* rt, const HxVal* a, HxVal* out) {
    if (a->kind == HX_ENTIER) { hx_assign_out(out, hx_int(-a->as.i)); return; }
    if (a->kind == HX_DECIMAL) { hx_assign_out(out, hx_float(-a->as.f)); return; }
    hx_raise(rt, "ErreurType", "Négation impossible sur un type " + hx_type_name(*a) + ".");
}

static void rt_op_not(HxRuntimeAPI*, const HxVal* a, HxVal* out) {
    hx_assign_out(out, hx_bool(!hx_val_is_truthy(*a)));
}

static void rt_op_eq(HxRuntimeAPI*, const HxVal* a, const HxVal* b, HxVal* out) {
    hx_assign_out(out, hx_bool(hx_val_equals(*a, *b)));
}

static void rt_op_neq(HxRuntimeAPI*, const HxVal* a, const HxVal* b, HxVal* out) {
    hx_assign_out(out, hx_bool(!hx_val_equals(*a, *b)));
}

static void rt_op_lt(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    int c = hx_val_compare(rt, *a, *b);
    if (!rt->has_exception) hx_assign_out(out, hx_bool(c < 0));
}

static void rt_op_le(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    int c = hx_val_compare(rt, *a, *b);
    if (!rt->has_exception) hx_assign_out(out, hx_bool(c <= 0));
}

static void rt_op_gt(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    int c = hx_val_compare(rt, *a, *b);
    if (!rt->has_exception) hx_assign_out(out, hx_bool(c > 0));
}

static void rt_op_ge(HxRuntimeAPI* rt, const HxVal* a, const HxVal* b, HxVal* out) {
    int c = hx_val_compare(rt, *a, *b);
    if (!rt->has_exception) hx_assign_out(out, hx_bool(c >= 0));
}

static void rt_op_in(HxRuntimeAPI* rt, const HxVal* elem, const HxVal* container, HxVal* out) {
    switch (container->kind) {
        case HX_LISTE: {
            auto* l = static_cast<HxList*>(container->as.obj);
            bool found = false;
            for (const auto& x : l->items) if (hx_val_equals(x, *elem)) { found = true; break; }
            hx_assign_out(out, hx_bool(found));
            return;
        }
        case HX_TUPLE: {
            auto* t = static_cast<HxTuple*>(container->as.obj);
            bool found = false;
            for (const auto& x : t->items) if (hx_val_equals(x, *elem)) { found = true; break; }
            hx_assign_out(out, hx_bool(found));
            return;
        }
        case HX_ENSEMBLE: {
            auto* s = static_cast<HxSet*>(container->as.obj);
            hx_assign_out(out, hx_bool(hx_set_has(s, *elem)));
            return;
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(container->as.obj);
            hx_assign_out(out, hx_bool(hx_dict_has(d, *elem)));
            return;
        }
        case HX_TEXTE: {
            if (elem->kind != HX_TEXTE) {
                hx_raise(rt, "ErreurType", "L'opérateur 'dans' sur un texte attend un sous-texte.");
                return;
            }
            const auto& hay = static_cast<HxString*>(container->as.obj)->data;
            const auto& needle = static_cast<HxString*>(elem->as.obj)->data;
            hx_assign_out(out, hx_bool(hay.find(needle) != std::string::npos));
            return;
        }
        default:
            hx_raise(rt, "ErreurType", "Impossible d'utiliser 'dans' sur un type " + hx_type_name(*container) + ".");
    }
}

static int64_t rt_to_bool(HxRuntimeAPI*, const HxVal* v) {
    return (v && hx_val_is_truthy(*v)) ? 1 : 0;
}

static int64_t rt_to_i64(HxRuntimeAPI* rt, const HxVal* v) {
    if (!v) return 0;
    if (v->kind == HX_ENTIER) return v->as.i;
    if (v->kind == HX_DECIMAL) return static_cast<int64_t>(v->as.f);
    if (v->kind == HX_BOOL) return v->as.i;
    hx_raise(rt, "ErreurType", "Un entier était attendu, obtenu " + hx_type_name(*v) + ".");
    return 0;
}

static double rt_to_f64(HxRuntimeAPI* rt, const HxVal* v) {
    if (!v) return 0.0;
    if (v->kind == HX_DECIMAL) return v->as.f;
    if (v->kind == HX_ENTIER) return static_cast<double>(v->as.i);
    hx_raise(rt, "ErreurType", "Un nombre était attendu, obtenu " + hx_type_name(*v) + ".");
    return 0.0;
}

// --- Indexing, Slicing, Iteration ---

static void rt_index_get(HxRuntimeAPI* rt, const HxVal* target, const HxVal* idx, HxVal* out) {
    if (target->kind == HX_LISTE) {
        int64_t n = 0;
        if (!hx_val_as_int(*idx, n)) { hx_raise(rt, "ErreurType", "Indice de liste non numérique."); return; }
        auto* l = static_cast<HxList*>(target->as.obj);
        int64_t sz = static_cast<int64_t>(l->items.size());
        if (n < 0) n += sz;
        if (n < 0 || n >= sz) { hx_raise(rt, "ErreurIndice", "Indice de liste hors limites (" + std::to_string(n) + ")."); return; }
        HxVal v = l->items[static_cast<size_t>(n)];
        hx_retain_val(v);
        hx_assign_out(out, v);
        return;
    }
    if (target->kind == HX_TUPLE) {
        int64_t n = 0;
        if (!hx_val_as_int(*idx, n)) { hx_raise(rt, "ErreurType", "Indice de tuple non numérique."); return; }
        auto* t = static_cast<HxTuple*>(target->as.obj);
        int64_t sz = static_cast<int64_t>(t->items.size());
        if (n < 0) n += sz;
        if (n < 0 || n >= sz) { hx_raise(rt, "ErreurIndice", "Indice de tuple hors limites."); return; }
        HxVal v = t->items[static_cast<size_t>(n)];
        hx_retain_val(v);
        hx_assign_out(out, v);
        return;
    }
    if (target->kind == HX_TEXTE) {
        int64_t n = 0;
        if (!hx_val_as_int(*idx, n)) { hx_raise(rt, "ErreurType", "Indice de texte non numérique."); return; }
        std::string ch;
        if (!hexal::utf8CharAt(static_cast<HxString*>(target->as.obj)->data, n, ch)) {
            hx_raise(rt, "ErreurIndice", "Indice de texte hors limites.");
            return;
        }
        hx_assign_out(out, hx_str_new(ch));
        return;
    }
    if (target->kind == HX_DICO) {
        auto* d = static_cast<HxDict*>(target->as.obj);
        HxVal val = hx_nul();
        if (!hx_dict_get(d, *idx, val)) {
            hx_raise(rt, "ErreurCle", "Clé introuvable dans le dictionnaire : " + hx_val_to_string(*idx, true) + ".");
            return;
        }
        hx_assign_out(out, val);
        return;
    }
    hx_raise(rt, "ErreurType", "Le type " + hx_type_name(*target) + " ne peut pas être indexé.");
}

static void rt_index_set(HxRuntimeAPI* rt, const HxVal* target, const HxVal* idx, const HxVal* val) {
    if (target->kind == HX_LISTE) {
        int64_t n = 0;
        if (!hx_val_as_int(*idx, n)) { hx_raise(rt, "ErreurType", "Indice de liste non numérique."); return; }
        auto* l = static_cast<HxList*>(target->as.obj);
        int64_t sz = static_cast<int64_t>(l->items.size());
        if (n < 0) n += sz;
        if (n < 0 || n >= sz) { hx_raise(rt, "ErreurIndice", "Indice de liste hors limites."); return; }
        HxVal c = *val;
        hx_retain_val(c);
        hx_release_val(l->items[static_cast<size_t>(n)]);
        l->items[static_cast<size_t>(n)] = c;
        return;
    }
    if (target->kind == HX_DICO) {
        auto* d = static_cast<HxDict*>(target->as.obj);
        hx_dict_set(d, *idx, *val);
        return;
    }
    hx_raise(rt, "ErreurType", "Le type " + hx_type_name(*target) + " n'autorise pas la modification par indice.");
}

static void normalize_slice(int64_t len, const HxVal* s, const HxVal* e, const HxVal* st,
                            int64_t& start, int64_t& stop, int64_t& step, bool& ok, HxRuntimeAPI* rt) {
    step = 1;
    if (st && st->kind != HX_NUL) {
        if (!hx_val_as_int(*st, step) || step == 0) {
            hx_raise(rt, "ErreurValeur", "Le pas de découpage doit être un entier non nul.");
            ok = false;
            return;
        }
    }
    if (step > 0) {
        start = 0;
        stop = len;
        if (s && s->kind != HX_NUL) { hx_val_as_int(*s, start); if (start < 0) start += len; start = std::clamp<int64_t>(start, 0, len); }
        if (e && e->kind != HX_NUL) { hx_val_as_int(*e, stop);  if (stop < 0) stop += len;  stop = std::clamp<int64_t>(stop, 0, len); }
    } else {
        start = len - 1;
        stop = -1;
        if (s && s->kind != HX_NUL) { hx_val_as_int(*s, start); if (start < 0) start += len; start = std::clamp<int64_t>(start, -1, len - 1); }
        if (e && e->kind != HX_NUL) { hx_val_as_int(*e, stop);  if (stop < 0) stop += len;  stop = std::clamp<int64_t>(stop, -1, len - 1); }
    }
    ok = true;
}

static void rt_slice_get(HxRuntimeAPI* rt, const HxVal* target, const HxVal* s, const HxVal* e, const HxVal* st, HxVal* out) {
    if (target->kind == HX_LISTE || target->kind == HX_TUPLE) {
        const auto& src = target->kind == HX_LISTE
            ? static_cast<HxList*>(target->as.obj)->items
            : static_cast<HxTuple*>(target->as.obj)->items;
        int64_t start = 0, stop = 0, step = 1;
        bool ok = false;
        normalize_slice(static_cast<int64_t>(src.size()), s, e, st, start, stop, step, ok, rt);
        if (!ok) return;
        std::vector<HxVal> res;
        if (step > 0) {
            for (int64_t i = start; i < stop; i += step) { HxVal c = src[static_cast<size_t>(i)]; hx_retain_val(c); res.push_back(c); }
        } else {
            for (int64_t i = start; i > stop; i += step) { HxVal c = src[static_cast<size_t>(i)]; hx_retain_val(c); res.push_back(c); }
        }
        if (target->kind == HX_LISTE) {
            auto* l = new HxList(); l->items = std::move(res);
            hx_assign_out(out, hx_make_obj_val(l));
        } else {
            auto* t = new HxTuple(); t->items = std::move(res);
            hx_assign_out(out, hx_make_obj_val(t));
        }
        return;
    }
    if (target->kind == HX_TEXTE) {
        const auto& str = static_cast<HxString*>(target->as.obj)->data;
        std::vector<std::string> chars;
        for (size_t i = 0; i < str.size(); ) {
            size_t len = hexal::utf8CharLen(static_cast<unsigned char>(str[i]));
            if (i + len > str.size()) len = str.size() - i;
            chars.push_back(str.substr(i, len));
            i += len;
        }
        int64_t start = 0, stop = 0, step = 1;
        bool ok = false;
        normalize_slice(static_cast<int64_t>(chars.size()), s, e, st, start, stop, step, ok, rt);
        if (!ok) return;
        std::string res;
        if (step > 0) {
            for (int64_t i = start; i < stop; i += step) res += chars[static_cast<size_t>(i)];
        } else {
            for (int64_t i = start; i > stop; i += step) res += chars[static_cast<size_t>(i)];
        }
        hx_assign_out(out, hx_str_new(res));
        return;
    }
    hx_raise(rt, "ErreurType", "Le type " + hx_type_name(*target) + " ne prend pas en charge le découpage.");
}

static int64_t rt_iter_begin(HxRuntimeAPI* rt, const HxVal* iterable, HxVal* iter_out) {
    if (iterable->kind == HX_LISTE) {
        rt_copy_val(iter_out, iterable);
        return static_cast<int64_t>(static_cast<HxList*>(iterable->as.obj)->items.size());
    }
    if (iterable->kind == HX_TUPLE) {
        auto* t = static_cast<HxTuple*>(iterable->as.obj);
        auto* l = new HxList();
        l->items.reserve(t->items.size());
        for (const auto& x : t->items) { HxVal c = x; hx_retain_val(c); l->items.push_back(c); }
        hx_assign_out(iter_out, hx_make_obj_val(l));
        return static_cast<int64_t>(l->items.size());
    }
    if (iterable->kind == HX_ENSEMBLE) {
        auto* s = static_cast<HxSet*>(iterable->as.obj);
        auto* l = new HxList();
        l->items.reserve(s->items.size());
        for (const auto& x : s->items) { HxVal c = x; hx_retain_val(c); l->items.push_back(c); }
        hx_assign_out(iter_out, hx_make_obj_val(l));
        return static_cast<int64_t>(l->items.size());
    }
    if (iterable->kind == HX_DICO) {
        auto* d = static_cast<HxDict*>(iterable->as.obj);
        auto* l = new HxList();
        l->items.reserve(d->entries.size());
        for (const auto& kv : d->entries) { HxVal c = kv.first; hx_retain_val(c); l->items.push_back(c); }
        hx_assign_out(iter_out, hx_make_obj_val(l));
        return static_cast<int64_t>(l->items.size());
    }
    if (iterable->kind == HX_TEXTE) {
        const auto& s = static_cast<HxString*>(iterable->as.obj)->data;
        auto* l = new HxList();
        for (size_t i = 0; i < s.size(); ) {
            size_t len = hexal::utf8CharLen(static_cast<unsigned char>(s[i]));
            if (i + len > s.size()) len = s.size() - i;
            l->items.push_back(hx_str_new(s.substr(i, len)));
            i += len;
        }
        hx_assign_out(iter_out, hx_make_obj_val(l));
        return static_cast<int64_t>(l->items.size());
    }
    hx_raise(rt, "ErreurType", "Impossible d'itérer sur un type " + hx_type_name(*iterable) + ".");
    return 0;
}

static void rt_iter_item(HxRuntimeAPI*, const HxVal* iter_seq, int64_t idx, HxVal* out) {
    if (!iter_seq || iter_seq->kind != HX_LISTE) { hx_assign_out(out, hx_nul()); return; }
    auto* l = static_cast<HxList*>(iter_seq->as.obj);
    if (idx < 0 || static_cast<size_t>(idx) >= l->items.size()) { hx_assign_out(out, hx_nul()); return; }
    HxVal v = l->items[static_cast<size_t>(idx)];
    hx_retain_val(v);
    hx_assign_out(out, v);
}

// --- OOP, Attributes, Method & Function Calls ---

static bool lookup_class_method(HxGlobalState* gs, const std::string& class_name,
                                const std::string& method_name, HxVal& out_fn) {
    std::string cur = class_name;
    while (!cur.empty()) {
        auto it = gs->classes.find(cur);
        if (it == gs->classes.end()) break;
        auto mit = it->second->methods.find(method_name);
        if (mit != it->second->methods.end()) {
            out_fn = mit->second;
            hx_retain_val(out_fn);
            return true;
        }
        cur = it->second->parent;
    }
    return false;
}

static void rt_call_val(HxRuntimeAPI* rt, const HxVal* callee, const HxVal* args, int64_t argc, HxVal* out) {
    if (!callee || callee->kind != HX_FONCTION || !callee->as.obj) {
        hx_raise(rt, "ErreurType", "La valeur de type " + (callee ? hx_type_name(*callee) : "nul") + " n'est pas appelable.");
        return;
    }
    auto* cl = static_cast<HxClosure*>(callee->as.obj);
    if (cl->bound_self.kind != HX_NUL) {
        std::vector<HxVal> all;
        all.reserve(static_cast<size_t>(argc) + 1);
        all.push_back(cl->bound_self);
        for (int64_t i = 0; i < argc; ++i) all.push_back(args[i]);
        if (cl->native_fn) {
            cl->native_fn(rt, all.data(), static_cast<int64_t>(all.size()), out);
        } else if (cl->fn) {
            cl->fn(rt, all.data(), out, cl, static_cast<int64_t>(all.size()));
        }
        return;
    }
    if (cl->native_fn) {
        cl->native_fn(rt, args, argc, out);
        return;
    }
    if (cl->fn) {
        cl->fn(rt, args, out, cl, argc);
        return;
    }
    hx_raise(rt, "ErreurSysteme", "Fonction invalide ou non initialisée.");
}

static void rt_attr_get(HxRuntimeAPI* rt, const HxVal* obj, const char* name, HxVal* out) {
    std::string attr = name ? name : "";
    if (obj->kind == HX_OBJET) {
        auto* o = static_cast<HxObject*>(obj->as.obj);
        auto it = o->fields.find(attr);
        if (it != o->fields.end()) {
            HxVal v = it->second;
            hx_retain_val(v);
            hx_assign_out(out, v);
            return;
        }
        if (!o->is_module) {
            HxVal mfn = hx_nul();
            {
                auto* gs = hx_gs(rt);
                std::lock_guard<std::mutex> lk(gs->mtx);
                lookup_class_method(gs, o->class_name, attr, mfn);
            }
            if (mfn.kind == HX_FONCTION) {
                auto* orig = static_cast<HxClosure*>(mfn.as.obj);
                auto* bound = new HxClosure();
                bound->fn = orig->fn;
                bound->native_fn = orig->native_fn;
                bound->name = o->class_name + "." + attr;
                bound->arity = orig->arity;
                bound->vm_cookie = orig->vm_cookie;
                for (const auto& c : orig->captures) { HxVal cc = c; hx_retain_val(cc); bound->captures.push_back(cc); }
                bound->bound_self = *obj;
                hx_retain_val(bound->bound_self);
                hx_release_val(mfn);
                hx_assign_out(out, hx_make_obj_val(bound));
                return;
            }
        }
        hx_raise(rt, "ErreurAttribut", "L'objet '" + o->class_name + "' ne possède pas l'attribut '" + attr + "'.");
        return;
    }
    if (obj->kind == HX_ERREUR) {
        auto* er = static_cast<HxError*>(obj->as.obj);
        if (attr == "type") { hx_assign_out(out, hx_str_new(er->err_type)); return; }
        if (attr == "message") { hx_assign_out(out, hx_str_new(er->message)); return; }
        if (attr == "fichier") { hx_assign_out(out, hx_str_new(er->file)); return; }
        if (attr == "ligne") { hx_assign_out(out, hx_int(er->line)); return; }
        if (attr == "trace") { hx_assign_out(out, hx_str_new(er->trace)); return; }
    }
    if (obj->kind == HX_ENUM) {
        auto* e = static_cast<HxEnumVal*>(obj->as.obj);
        if (attr == "nom" || attr == "variante") { hx_assign_out(out, hx_str_new(e->variant_name)); return; }
        if (attr == "valeur" && !e->payload.empty()) { HxVal v = e->payload[0]; hx_retain_val(v); hx_assign_out(out, v); return; }
        if (attr == "valeurs") {
            auto* l = new HxList();
            for (const auto& p : e->payload) { HxVal c = p; hx_retain_val(c); l->items.push_back(c); }
            hx_assign_out(out, hx_make_obj_val(l));
            return;
        }
    }
    if (obj->kind == HX_DICO && obj->as.obj) {
        auto* d = static_cast<HxDict*>(obj->as.obj);
        HxVal k = hx_str_new(attr);
        HxVal val = hx_nul();
        bool found = hx_dict_get(d, k, val);
        hx_release_val(k);
        if (found) {
            hx_assign_out(out, val);
            return;
        }
    }
    if (obj->kind == HX_HANDLE && obj->as.obj) {
        auto* h = static_cast<HxHandleObj*>(obj->as.obj);
        if (h->on_attr_get && h->on_attr_get(rt, h->native_ptr, h->type_tag.c_str(), attr.c_str(), out)) {
            return;
        }
    }
    hx_raise(rt, "ErreurAttribut", "Le type '" + hx_type_name(*obj) + "' ne possède pas l'attribut '" + attr + "'.");
}

static void rt_attr_set(HxRuntimeAPI* rt, const HxVal* obj, const char* name, const HxVal* val) {
    if (obj->kind == HX_DICO && obj->as.obj) {
        HxVal k = hx_str_new(name ? name : "");
        hx_dict_set(static_cast<HxDict*>(obj->as.obj), k, *val);
        hx_release_val(k);
        return;
    }
    if (obj->kind == HX_HANDLE && obj->as.obj) {
        auto* h = static_cast<HxHandleObj*>(obj->as.obj);
        if (h->on_attr_set && h->on_attr_set(rt, h->native_ptr, h->type_tag.c_str(), name ? name : "", val)) {
            return;
        }
        hx_raise(rt, "ErreurAttribut", "Attribut '" + std::string(name ? name : "") + "' non modifiable sur '" + h->type_tag + "'.");
        return;
    }
    if (obj->kind != HX_OBJET) {
        hx_raise(rt, "ErreurAttribut", "Impossible de modifier un attribut sur le type '" + hx_type_name(*obj) + "'.");
        return;
    }
    auto* o = static_cast<HxObject*>(obj->as.obj);
    std::string attr = name ? name : "";
    HxVal c = *val;
    hx_retain_val(c);
    auto it = o->fields.find(attr);
    if (it != o->fields.end()) {
        hx_release_val(it->second);
        it->second = c;
    } else {
        o->fields[attr] = c;
        o->field_order.push_back(attr);
    }
}

static void rt_method_call(HxRuntimeAPI* rt, const HxVal* obj, const char* name,
                           const HxVal* args, int64_t argc, HxVal* out) {
    std::string mname = name ? name : "";
    if (obj->kind == HX_HANDLE && obj->as.obj) {
        auto* h = static_cast<HxHandleObj*>(obj->as.obj);
        if (h->on_method && h->on_method(rt, h->native_ptr, h->type_tag.c_str(), mname.c_str(), args, argc, out)) {
            return;
        }
        if (mname == "vers_texte" && argc == 0) {
            hx_assign_out(out, hx_str_new(hx_val_to_string(*obj, false)));
            return;
        }
        hx_raise(rt, "ErreurAttribut", "Méthode '" + mname + "' introuvable sur '" + h->type_tag + "'.");
        return;
    }
    if (obj->kind != HX_OBJET && hx_dispatch_builtin_method(rt, obj, name, args, argc, out)) {
        return;
    }
    if (obj->kind == HX_DICO && obj->as.obj) {
        auto* d = static_cast<HxDict*>(obj->as.obj);
        if (mname == "json") {
            HxVal kc = hx_str_new("corps"), cv = hx_nul();
            bool hasCorps = hx_dict_get(d, kc, cv);
            hx_release_val(kc);
            if (hasCorps) {
                std::string body = hx_val_to_string(cv);
                hx_release_val(cv);
                HxVal parsed = hx_json_parse_string(rt, body);
                if (!rt->has_exception) hx_assign_out(out, parsed);
                else hx_release_val(parsed);
                return;
            }
        }
        if (mname == "texte") {
            HxVal kc = hx_str_new("corps"), cv = hx_nul();
            bool hasCorps = hx_dict_get(d, kc, cv);
            hx_release_val(kc);
            if (hasCorps) {
                hx_assign_out(out, hx_str_new(hx_val_to_string(cv)));
                hx_release_val(cv);
                return;
            }
        }
        HxVal fk = hx_str_new(mname), fv = hx_nul();
        if (hx_dict_get(d, fk, fv)) {
            hx_release_val(fk);
            if (fv.kind == HX_FONCTION) {
                rt_call_val(rt, &fv, args, argc, out);
                hx_release_val(fv);
                return;
            }
            hx_release_val(fv);
        } else {
            hx_release_val(fk);
        }
    }
    if (obj->kind == HX_OBJET) {
        auto* o = static_cast<HxObject*>(obj->as.obj);
        // Module function or callable field
        auto fit = o->fields.find(mname);
        if (fit != o->fields.end() && fit->second.kind == HX_FONCTION) {
            HxVal fn = fit->second;
            hx_retain_val(fn);
            rt_call_val(rt, &fn, args, argc, out);
            hx_release_val(fn);
            return;
        }
        // Class method dispatch (with `moi` as arg 0)
        if (!o->is_module) {
            HxVal mfn = hx_nul();
            {
                auto* gs = hx_gs(rt);
                std::lock_guard<std::mutex> lk(gs->mtx);
                lookup_class_method(gs, o->class_name, mname, mfn);
            }
            if (mfn.kind == HX_FONCTION) {
                std::vector<HxVal> all;
                all.reserve(static_cast<size_t>(argc) + 1);
                all.push_back(*obj);
                for (int64_t i = 0; i < argc; ++i) all.push_back(args[i]);
                rt_call_val(rt, &mfn, all.data(), static_cast<int64_t>(all.size()), out);
                hx_release_val(mfn);
                return;
            }
        }
        if (mname == "vers_texte" && argc == 0) {
            hx_assign_out(out, hx_str_new(hx_val_to_string(*obj, false)));
            return;
        }
    }
    hx_raise(rt, "ErreurAttribut", "Méthode '" + mname + "' introuvable sur le type '" + hx_type_name(*obj) + "'.");
}

static void rt_register_class(HxRuntimeAPI* rt, const char* name, const char* parent_name, int64_t is_struct) {
    auto* gs = hx_gs(rt);
    std::lock_guard<std::mutex> lk(gs->mtx);
    std::string cname = name ? name : "";
    auto def = std::make_unique<HxClassDef>();
    def->name = cname;
    def->parent = parent_name ? parent_name : "";
    def->is_struct = is_struct != 0;
    gs->classes[cname] = std::move(def);
}

static void rt_register_method(HxRuntimeAPI* rt, const char* class_name, const char* method_name, const HxVal* fn_val) {
    auto* gs = hx_gs(rt);
    std::lock_guard<std::mutex> lk(gs->mtx);
    auto it = gs->classes.find(class_name ? class_name : "");
    if (it == gs->classes.end() || !fn_val) return;
    HxVal c = *fn_val;
    hx_retain_val(c);
    std::string mn = method_name ? method_name : "";
    auto old = it->second->methods.find(mn);
    if (old != it->second->methods.end()) hx_release_val(old->second);
    it->second->methods[mn] = c;
}

static void rt_register_field(HxRuntimeAPI* rt, const char* class_name, const char* field_name, const HxVal* default_val) {
    auto* gs = hx_gs(rt);
    std::lock_guard<std::mutex> lk(gs->mtx);
    auto it = gs->classes.find(class_name ? class_name : "");
    if (it == gs->classes.end()) return;
    HxVal c = default_val ? *default_val : hx_nul();
    hx_retain_val(c);
    it->second->field_defaults.emplace_back(field_name ? field_name : "", c);
}

static void rt_super_call(HxRuntimeAPI* rt, const HxVal* self_obj, const char* cur_class,
                          const char* method_name, const HxVal* args, int64_t argc, HxVal* out) {
    auto* gs = hx_gs(rt);
    std::string parent;
    HxVal mfn = hx_nul();
    {
        std::lock_guard<std::mutex> lk(gs->mtx);
        auto it = gs->classes.find(cur_class ? cur_class : "");
        if (it != gs->classes.end()) {
            parent = it->second->parent;
            if (!parent.empty()) lookup_class_method(gs, parent, method_name ? method_name : "", mfn);
        }
    }
    if (mfn.kind != HX_FONCTION) {
        hx_raise(rt, "ErreurAttribut", "Méthode parente '" + std::string(method_name ? method_name : "") + "' introuvable.");
        return;
    }
    std::vector<HxVal> all;
    all.reserve(static_cast<size_t>(argc) + 1);
    all.push_back(*self_obj);
    for (int64_t i = 0; i < argc; ++i) all.push_back(args[i]);
    rt_call_val(rt, &mfn, all.data(), static_cast<int64_t>(all.size()), out);
    hx_release_val(mfn);
}

static int64_t rt_is_instance(HxRuntimeAPI* rt, const HxVal* obj, const char* class_name) {
    if (!obj || !class_name) return 0;
    std::string target = class_name;
    if (hx_type_name(*obj) == target) return 1;
    if (obj->kind == HX_OBJET) {
        auto* o = static_cast<HxObject*>(obj->as.obj);
        auto* gs = hx_gs(rt);
        std::lock_guard<std::mutex> lk(gs->mtx);
        std::string cur = o->class_name;
        while (!cur.empty()) {
            if (cur == target) return 1;
            auto it = gs->classes.find(cur);
            if (it == gs->classes.end()) break;
            cur = it->second->parent;
        }
    }
    if (obj->kind == HX_ERREUR && target == "Erreur") return 1;
    return 0;
}

// --- Stack Frames & Exceptions ---

static void rt_frame_push(HxRuntimeAPI* rt, const char* func_name, const char* file_name, int64_t line) {
    auto* tc = hx_tc(rt);
    if (!tc) return;
    if (tc->frames.size() >= 1000) {
        hx_raise(rt, "ErreurRecursion", "Profondeur maximale d'appels dépassée (1000).");
        return;
    }
    tc->frames.push_back({func_name ? func_name : "", file_name ? file_name : "", line});
}

static void rt_frame_line(HxRuntimeAPI* rt, int64_t line) {
    auto* tc = hx_tc(rt);
    if (tc && !tc->frames.empty()) tc->frames.back().line = line;
}

static void rt_frame_pop(HxRuntimeAPI* rt) {
    auto* tc = hx_tc(rt);
    if (tc && !tc->frames.empty()) tc->frames.pop_back();
}

static void rt_throw_val(HxRuntimeAPI* rt, const HxVal* err_val) {
    if (!err_val) { hx_raise(rt, "Erreur", "Erreur inconnue."); return; }
    if (err_val->kind == HX_ERREUR) {
        auto* tc = hx_tc(rt);
        auto* er = static_cast<HxError*>(err_val->as.obj);
        if (er->trace.empty()) er->trace = hx_format_traceback(rt);
        HxVal v = *err_val;
        hx_retain_val(v);
        if (tc) {
            hx_release_val(tc->active_exception);
            tc->active_exception = v;
        }
        rt->has_exception = 1;
        return;
    }
    hx_raise(rt, "Erreur", hx_val_to_string(*err_val));
}

static int64_t rt_catch_check(HxRuntimeAPI* rt, const char* err_type, HxVal* out_err) {
    if (!rt->has_exception) return 0;
    auto* tc = hx_tc(rt);
    if (!tc) return 0;
    std::string wanted = err_type ? err_type : "";
    bool match = wanted.empty() || wanted == "Erreur" || wanted == "auto" || wanted == "tout";
    if (!match && tc->active_exception.kind == HX_ERREUR) {
        auto* er = static_cast<HxError*>(tc->active_exception.as.obj);
        if (er->err_type == wanted) match = true;
    }
    if (!match) return 0;
    HxVal e = tc->active_exception;
    tc->active_exception = hx_nul();
    rt->has_exception = 0;
    hx_assign_out(out_err, e);
    return 1;
}

static void rt_get_exc(HxRuntimeAPI* rt, HxVal* out) {
    auto* tc = hx_tc(rt);
    if (!tc || !rt->has_exception) { hx_assign_out(out, hx_nul()); return; }
    HxVal v = tc->active_exception;
    hx_retain_val(v);
    hx_assign_out(out, v);
}

static void rt_clear_exc(HxRuntimeAPI* rt) {
    auto* tc = hx_tc(rt);
    if (tc) hx_release_val(tc->active_exception);
    rt->has_exception = 0;
}

static void rt_restore_exc(HxRuntimeAPI* rt, const HxVal* err_val) {
    if (!err_val || err_val->kind == HX_NUL) return;
    auto* tc = hx_tc(rt);
    if (!tc) return;
    HxVal v = *err_val;
    hx_retain_val(v);
    hx_release_val(tc->active_exception);
    tc->active_exception = v;
    rt->has_exception = 1;
}

static void rt_print_unhandled_exc(HxRuntimeAPI* rt) {
    if (!rt->has_exception) return;
    auto* tc = hx_tc(rt);
    if (tc && tc->active_exception.kind == HX_ERREUR) {
        auto* er = static_cast<HxError*>(tc->active_exception.as.obj);
        if (!er->trace.empty()) std::cerr << er->trace;
        std::cerr << er->err_type << " : " << er->message << "\n";
    } else if (tc) {
        std::cerr << "Erreur non interceptée : " << hx_val_to_string(tc->active_exception) << "\n";
    }
}

static void rt_format_str(HxRuntimeAPI*, const HxVal* parts, int64_t count, HxVal* out) {
    std::string res;
    for (int64_t i = 0; i < count; ++i) {
        res += hx_val_to_string(parts[i], false);
    }
    hx_assign_out(out, hx_str_new(res));
}

// ============================================================================
// Built-in Functions (Global)
// ============================================================================

static void rt_builtin_call(HxRuntimeAPI* rt, const char* name, const HxVal* args, int64_t argc, HxVal* out) {
    std::string fn = name ? name : "";

    if (fn == "afficher") {
        for (int64_t i = 0; i < argc; ++i) {
            if (i) std::cout << " ";
            std::cout << hx_val_to_string(args[i], false);
        }
        std::cout << "\n";
        std::cout.flush();
        hx_assign_out(out, hx_nul());
        return;
    }
    if (fn == "afficher_sans_saut") {
        for (int64_t i = 0; i < argc; ++i) {
            if (i) std::cout << " ";
            std::cout << hx_val_to_string(args[i], false);
        }
        std::cout.flush();
        hx_assign_out(out, hx_nul());
        return;
    }
    if (fn == "saisir") {
        if (argc >= 1) {
            std::cout << hx_val_to_string(args[0], false);
            std::cout.flush();
        }
        std::string line;
        if (!std::getline(std::cin, line)) line = "";
        if (!line.empty() && line.back() == '\r') line.pop_back();
        hx_assign_out(out, hx_str_new(line));
        return;
    }
    if (fn == "longueur") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "longueur() attend exactement 1 argument."); return; }
        const HxVal& a = args[0];
        if (a.kind == HX_TEXTE) { hx_assign_out(out, hx_int(static_cast<int64_t>(hexal::utf8Length(static_cast<HxString*>(a.as.obj)->data)))); return; }
        if (a.kind == HX_LISTE) { hx_assign_out(out, hx_int(static_cast<int64_t>(static_cast<HxList*>(a.as.obj)->items.size()))); return; }
        if (a.kind == HX_DICO) { hx_assign_out(out, hx_int(static_cast<int64_t>(static_cast<HxDict*>(a.as.obj)->entries.size()))); return; }
        if (a.kind == HX_TUPLE) { hx_assign_out(out, hx_int(static_cast<int64_t>(static_cast<HxTuple*>(a.as.obj)->items.size()))); return; }
        if (a.kind == HX_ENSEMBLE) { hx_assign_out(out, hx_int(static_cast<int64_t>(static_cast<HxSet*>(a.as.obj)->items.size()))); return; }
        hx_raise(rt, "ErreurType", "longueur() ne s'applique pas au type " + hx_type_name(a) + ".");
        return;
    }
    if (fn == "texte") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "texte() attend 1 argument."); return; }
        hx_assign_out(out, hx_str_new(hx_val_to_string(args[0], false)));
        return;
    }
    if (fn == "entier") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "entier() attend 1 argument."); return; }
        const HxVal& a = args[0];
        if (a.kind == HX_ENTIER) { hx_assign_out(out, a); return; }
        if (a.kind == HX_DECIMAL) { hx_assign_out(out, hx_int(static_cast<int64_t>(a.as.f))); return; }
        if (a.kind == HX_BOOL) { hx_assign_out(out, hx_int(a.as.i)); return; }
        if (a.kind == HX_TEXTE) {
            try {
                const auto& s = static_cast<HxString*>(a.as.obj)->data;
                size_t pos = 0;
                int64_t v = std::stoll(s, &pos, 10);
                while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
                if (pos != s.size()) {
                    // Try parsing as double then truncating if e.g. "3.14"
                    double dv = std::stod(s, &pos);
                    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
                    if (pos != s.size()) throw std::invalid_argument("extra");
                    v = static_cast<int64_t>(dv);
                }
                hx_assign_out(out, hx_int(v));
                return;
            } catch (...) {
                hx_raise(rt, "ErreurValeur", "Impossible de convertir '" + static_cast<HxString*>(a.as.obj)->data + "' en entier.");
                return;
            }
        }
        hx_raise(rt, "ErreurType", "Conversion en entier impossible depuis " + hx_type_name(a) + ".");
        return;
    }
    if (fn == "decimal" || fn == "nombre") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", fn + "() attend 1 argument."); return; }
        const HxVal& a = args[0];
        if (a.kind == HX_DECIMAL) { hx_assign_out(out, a); return; }
        if (a.kind == HX_ENTIER) { hx_assign_out(out, fn == "decimal" ? hx_float(static_cast<double>(a.as.i)) : a); return; }
        if (a.kind == HX_BOOL) { hx_assign_out(out, hx_float(a.as.i ? 1.0 : 0.0)); return; }
        if (a.kind == HX_TEXTE) {
            try {
                const auto& s = static_cast<HxString*>(a.as.obj)->data;
                size_t pos = 0;
                double d = std::stod(s, &pos);
                while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) ++pos;
                if (pos != s.size()) throw std::invalid_argument("extra");
                hx_assign_out(out, hx_float(d));
                return;
            } catch (...) {
                hx_raise(rt, "ErreurValeur", "Impossible de convertir '" + static_cast<HxString*>(a.as.obj)->data + "' en nombre.");
                return;
            }
        }
        hx_raise(rt, "ErreurType", "Conversion en nombre impossible depuis " + hx_type_name(a) + ".");
        return;
    }
    if (fn == "booleen") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "booleen() attend 1 argument."); return; }
        hx_assign_out(out, hx_bool(hx_val_is_truthy(args[0])));
        return;
    }
    if (fn == "ajouter") {
        if (argc != 2) { hx_raise(rt, "ErreurValeur", "ajouter() attend 2 arguments."); return; }
        if (args[0].kind == HX_LISTE) {
            auto* l = static_cast<HxList*>(args[0].as.obj);
            HxVal c = args[1];
            hx_retain_val(c);
            l->items.push_back(c);
            HxVal lr = args[0];
            hx_retain_val(lr);
            hx_assign_out(out, lr);
            return;
        }
        if (args[0].kind == HX_ENSEMBLE) {
            hx_set_add(static_cast<HxSet*>(args[0].as.obj), args[1]);
            HxVal sr = args[0];
            hx_retain_val(sr);
            hx_assign_out(out, sr);
            return;
        }
        // Backward compatibility with HEXAL 0.5.0: ajouter(a, b) adds two numbers or strings
        rt_op_add(rt, &args[0], &args[1], out);
        return;
    }
    if (fn == "liste") {
        if (argc == 0) { hx_assign_out(out, hx_make_obj_val(new HxList())); return; }
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "liste() attend 0 ou 1 argument."); return; }
        HxVal seq = hx_nul();
        rt_iter_begin(rt, &args[0], &seq);
        if (rt->has_exception) { hx_release_val(seq); return; }
        // Make fresh copy if already a list
        if (args[0].kind == HX_LISTE) {
            auto* src = static_cast<HxList*>(args[0].as.obj);
            auto* copy = new HxList();
            for (const auto& x : src->items) { HxVal c = x; hx_retain_val(c); copy->items.push_back(c); }
            hx_release_val(seq);
            hx_assign_out(out, hx_make_obj_val(copy));
        } else {
            hx_assign_out(out, seq);
        }
        return;
    }
    if (fn == "tuple") {
        if (argc == 0) { hx_assign_out(out, hx_make_obj_val(new HxTuple())); return; }
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "tuple() attend 0 ou 1 argument."); return; }
        HxVal seq = hx_nul();
        rt_iter_begin(rt, &args[0], &seq);
        if (rt->has_exception) { hx_release_val(seq); return; }
        auto* l = static_cast<HxList*>(seq.as.obj);
        auto* t = new HxTuple();
        for (const auto& x : l->items) { HxVal c = x; hx_retain_val(c); t->items.push_back(c); }
        hx_release_val(seq);
        hx_assign_out(out, hx_make_obj_val(t));
        return;
    }
    if (fn == "ensemble") {
        if (argc == 0) { hx_assign_out(out, hx_make_obj_val(new HxSet())); return; }
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "ensemble() attend 0 ou 1 argument."); return; }
        HxVal seq = hx_nul();
        rt_iter_begin(rt, &args[0], &seq);
        if (rt->has_exception) { hx_release_val(seq); return; }
        auto* l = static_cast<HxList*>(seq.as.obj);
        auto* s = new HxSet();
        for (const auto& x : l->items) hx_set_add(s, x);
        hx_release_val(seq);
        hx_assign_out(out, hx_make_obj_val(s));
        return;
    }
    if (fn == "plage") {
        int64_t start = 0, stop = 0, step = 1;
        if (argc == 1) {
            if (!hx_val_as_int(args[0], stop)) { hx_raise(rt, "ErreurType", "plage() attend des entiers."); return; }
        } else if (argc == 2) {
            if (!hx_val_as_int(args[0], start) || !hx_val_as_int(args[1], stop)) { hx_raise(rt, "ErreurType", "plage() attend des entiers."); return; }
        } else if (argc == 3) {
            if (!hx_val_as_int(args[0], start) || !hx_val_as_int(args[1], stop) || !hx_val_as_int(args[2], step)) { hx_raise(rt, "ErreurType", "plage() attend des entiers."); return; }
            if (step == 0) { hx_raise(rt, "ErreurValeur", "Le pas de plage() ne peut pas être 0."); return; }
        } else {
            hx_raise(rt, "ErreurValeur", "plage() attend 1, 2 ou 3 arguments."); return;
        }
        auto* l = new HxList();
        if (step > 0) {
            for (int64_t i = start; i < stop; i += step) l->items.push_back(hx_int(i));
        } else {
            for (int64_t i = start; i > stop; i += step) l->items.push_back(hx_int(i));
        }
        hx_assign_out(out, hx_make_obj_val(l));
        return;
    }
    if (fn == "type_de") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "type_de() attend 1 argument."); return; }
        hx_assign_out(out, hx_str_new(hx_type_name(args[0])));
        return;
    }
    if (fn == "est_instance") {
        if (argc != 2) { hx_raise(rt, "ErreurValeur", "est_instance() attend 2 arguments."); return; }
        std::string target = (args[1].kind == HX_FONCTION && args[1].as.obj)
            ? static_cast<HxClosure*>(args[1].as.obj)->name
            : hx_val_to_string(args[1]);
        hx_assign_out(out, hx_bool(rt_is_instance(rt, &args[0], target.c_str()) != 0));
        return;
    }
    if (fn == "abs") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "abs() attend 1 argument."); return; }
        if (args[0].kind == HX_ENTIER) { hx_assign_out(out, hx_int(std::llabs(args[0].as.i))); return; }
        if (args[0].kind == HX_DECIMAL) { hx_assign_out(out, hx_float(std::fabs(args[0].as.f))); return; }
        hx_raise(rt, "ErreurType", "abs() attend un nombre.");
        return;
    }
    if (fn == "min" || fn == "max") {
        bool isMax = (fn == "max");
        const HxVal* elems = args;
        int64_t count = argc;
        if (argc == 1 && args[0].kind == HX_LISTE) {
            auto* l = static_cast<HxList*>(args[0].as.obj);
            elems = l->items.data();
            count = static_cast<int64_t>(l->items.size());
        }
        if (count == 0) { hx_raise(rt, "ErreurValeur", fn + "() nécessite au moins un élément."); return; }
        HxVal best = elems[0];
        for (int64_t i = 1; i < count; ++i) {
            int c = hx_val_compare(rt, elems[i], best);
            if (rt->has_exception) return;
            if ((isMax && c > 0) || (!isMax && c < 0)) best = elems[i];
        }
        hx_retain_val(best);
        hx_assign_out(out, best);
        return;
    }
    if (fn == "somme") {
        if (argc != 1 || args[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "somme() attend une liste."); return; }
        auto* l = static_cast<HxList*>(args[0].as.obj);
        bool hasFloat = false;
        int64_t isum = 0;
        double fsum = 0.0;
        for (const auto& x : l->items) {
            if (x.kind == HX_ENTIER) { isum += x.as.i; fsum += static_cast<double>(x.as.i); }
            else if (x.kind == HX_DECIMAL) { hasFloat = true; fsum += x.as.f; }
            else { hx_raise(rt, "ErreurType", "somme() attend une liste de nombres."); return; }
        }
        hx_assign_out(out, hasFloat ? hx_float(fsum) : hx_int(isum));
        return;
    }
    if (fn == "trier") {
        if (argc < 1 || argc > 2 || args[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "trier() attend une liste."); return; }
        auto* src = static_cast<HxList*>(args[0].as.obj);
        auto* res = new HxList();
        for (const auto& x : src->items) { HxVal c = x; hx_retain_val(c); res->items.push_back(c); }
        if (argc == 1) {
            std::stable_sort(res->items.begin(), res->items.end(), [&](const HxVal& a, const HxVal& b) {
                if (rt->has_exception) return false;
                return hx_val_compare(rt, a, b) < 0;
            });
        } else {
            HxVal cmp = args[1];
            std::stable_sort(res->items.begin(), res->items.end(), [&](const HxVal& a, const HxVal& b) {
                if (rt->has_exception) return false;
                HxVal pair[2] = {a, b};
                HxVal r = hx_nul();
                rt_call_val(rt, &cmp, pair, 2, &r);
                bool less = false;
                if (r.kind == HX_BOOL) less = r.as.i != 0;
                else if (r.kind == HX_ENTIER) less = r.as.i < 0;
                else if (r.kind == HX_DECIMAL) less = r.as.f < 0.0;
                hx_release_val(r);
                return less;
            });
        }
        hx_assign_out(out, hx_make_obj_val(res));
        return;
    }
    if (fn == "inverser") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "inverser() attend 1 argument."); return; }
        if (args[0].kind == HX_LISTE) {
            auto* src = static_cast<HxList*>(args[0].as.obj);
            auto* res = new HxList();
            for (auto it = src->items.rbegin(); it != src->items.rend(); ++it) { HxVal c = *it; hx_retain_val(c); res->items.push_back(c); }
            hx_assign_out(out, hx_make_obj_val(res));
            return;
        }
        if (args[0].kind == HX_TEXTE) {
            const auto& s = static_cast<HxString*>(args[0].as.obj)->data;
            std::vector<std::string> chars;
            for (size_t i = 0; i < s.size(); ) {
                size_t len = hexal::utf8CharLen(static_cast<unsigned char>(s[i]));
                if (i + len > s.size()) len = s.size() - i;
                chars.push_back(s.substr(i, len));
                i += len;
            }
            std::string rev;
            for (auto it = chars.rbegin(); it != chars.rend(); ++it) rev += *it;
            hx_assign_out(out, hx_str_new(rev));
            return;
        }
        hx_raise(rt, "ErreurType", "inverser() attend une liste ou un texte.");
        return;
    }
    if (fn == "enumerer") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "enumerer() attend 1 argument."); return; }
        HxVal seq = hx_nul();
        int64_t n = rt_iter_begin(rt, &args[0], &seq);
        if (rt->has_exception) { hx_release_val(seq); return; }
        auto* l = static_cast<HxList*>(seq.as.obj);
        auto* res = new HxList();
        for (int64_t i = 0; i < n; ++i) {
            auto* tup = new HxTuple();
            tup->items.push_back(hx_int(i));
            HxVal item = l->items[static_cast<size_t>(i)];
            hx_retain_val(item);
            tup->items.push_back(item);
            res->items.push_back(hx_make_obj_val(tup));
        }
        hx_release_val(seq);
        hx_assign_out(out, hx_make_obj_val(res));
        return;
    }
    if (fn == "zipper") {
        if (argc != 2) { hx_raise(rt, "ErreurValeur", "zipper() attend 2 arguments."); return; }
        HxVal s1 = hx_nul(), s2 = hx_nul();
        int64_t n1 = rt_iter_begin(rt, &args[0], &s1);
        int64_t n2 = rt->has_exception ? 0 : rt_iter_begin(rt, &args[1], &s2);
        if (rt->has_exception) { hx_release_val(s1); hx_release_val(s2); return; }
        int64_t n = std::min(n1, n2);
        auto* l1 = static_cast<HxList*>(s1.as.obj);
        auto* l2 = static_cast<HxList*>(s2.as.obj);
        auto* res = new HxList();
        for (int64_t i = 0; i < n; ++i) {
            auto* tup = new HxTuple();
            HxVal a = l1->items[static_cast<size_t>(i)], b = l2->items[static_cast<size_t>(i)];
            hx_retain_val(a); hx_retain_val(b);
            tup->items.push_back(a); tup->items.push_back(b);
            res->items.push_back(hx_make_obj_val(tup));
        }
        hx_release_val(s1); hx_release_val(s2);
        hx_assign_out(out, hx_make_obj_val(res));
        return;
    }
    if (fn == "tout" || fn == "au_moins_un") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", fn + "() attend 1 argument."); return; }
        HxVal seq = hx_nul();
        int64_t n = rt_iter_begin(rt, &args[0], &seq);
        if (rt->has_exception) { hx_release_val(seq); return; }
        auto* l = static_cast<HxList*>(seq.as.obj);
        bool res = (fn == "tout");
        for (int64_t i = 0; i < n; ++i) {
            bool t = hx_val_is_truthy(l->items[static_cast<size_t>(i)]);
            if (fn == "tout" && !t) { res = false; break; }
            if (fn == "au_moins_un" && t) { res = true; break; }
        }
        hx_release_val(seq);
        hx_assign_out(out, hx_bool(res));
        return;
    }
    if (fn == "affirmer") {
        if (argc < 1 || argc > 2) { hx_raise(rt, "ErreurValeur", "affirmer() attend 1 ou 2 arguments."); return; }
        if (!hx_val_is_truthy(args[0])) {
            std::string msg = argc >= 2 ? hx_val_to_string(args[1]) : "Assertion échouée.";
            hx_raise(rt, "ErreurAssertion", msg);
            return;
        }
        hx_assign_out(out, hx_nul());
        return;
    }
    if (fn == "attendre" || fn == "await") {
        if (argc < 1) { hx_raise(rt, "ErreurValeur", "attendre() attend 1 argument."); return; }
        if (args[0].kind == HX_TACHE) {
            auto* task = static_cast<HxTask*>(args[0].as.obj);
            if (task->worker.joinable()) task->worker.join();
            std::lock_guard<std::mutex> lk(task->mtx);
            if (task->had_error) {
                rt->throw_val(rt, &task->error);
                return;
            }
            HxVal r = task->result;
            hx_retain_val(r);
            hx_assign_out(out, r);
            return;
        }
        HxVal v = args[0];
        hx_retain_val(v);
        hx_assign_out(out, v);
        return;
    }

    // Native Resultat<T, E> and Option<T> constructors (HEXAL 3.1.0)
    if (fn == "Succes") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "Succes(valeur) attend exactement 1 argument."); return; }
        rt_make_enum(rt, "Resultat", "Succes", args, 1, out);
        return;
    }
    if (fn == "Echec") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "Echec(erreur) attend exactement 1 argument."); return; }
        rt_make_enum(rt, "Resultat", "Echec", args, 1, out);
        return;
    }
    if (fn == "Quelque") {
        if (argc != 1) { hx_raise(rt, "ErreurValeur", "Quelque(valeur) attend exactement 1 argument."); return; }
        rt_make_enum(rt, "Option", "Quelque", args, 1, out);
        return;
    }
    if (fn == "Aucun") {
        rt_make_enum(rt, "Option", "Aucun", nullptr, 0, out);
        return;
    }
    if (fn == "__ns_Resultat") {
        auto* ns = new HxObject("Resultat", true);
        ns->fields["Succes"] = hx_native_fn_new("Resultat.Succes", [](HxRuntimeAPI* crt, const HxVal* a, int64_t n, HxVal* o) {
            if (n != 1) { hx_raise(crt, "ErreurValeur", "Resultat.Succes(valeur) attend 1 argument."); return; }
            rt_make_enum(crt, "Resultat", "Succes", a, 1, o);
        });
        ns->fields["Echec"] = hx_native_fn_new("Resultat.Echec", [](HxRuntimeAPI* crt, const HxVal* a, int64_t n, HxVal* o) {
            if (n != 1) { hx_raise(crt, "ErreurValeur", "Resultat.Echec(erreur) attend 1 argument."); return; }
            rt_make_enum(crt, "Resultat", "Echec", a, 1, o);
        });
        hx_assign_out(out, hx_make_obj_val(ns));
        return;
    }
    if (fn == "__ns_Option") {
        auto* ns = new HxObject("Option", true);
        ns->fields["Quelque"] = hx_native_fn_new("Option.Quelque", [](HxRuntimeAPI* crt, const HxVal* a, int64_t n, HxVal* o) {
            if (n != 1) { hx_raise(crt, "ErreurValeur", "Option.Quelque(valeur) attend 1 argument."); return; }
            rt_make_enum(crt, "Option", "Quelque", a, 1, o);
        });
        HxVal auc = hx_nul();
        rt_make_enum(rt, "Option", "Aucun", nullptr, 0, &auc);
        ns->fields["Aucun"] = auc;
        hx_assign_out(out, hx_make_obj_val(ns));
        return;
    }

    // Pattern matching runtime helpers (`selon` / `cas` HEXAL 3.1.0)
    if (fn == "__motif_variante") {
        if (argc < 4) { hx_assign_out(out, hx_bool(false)); return; }
        const HxVal& subj = args[0];
        std::string en = hx_val_to_string(args[1]);
        std::string vn = hx_val_to_string(args[2]);
        int64_t reqArity = -1;
        hx_val_as_int(args[3], reqArity);
        if (subj.kind == HX_ENUM && subj.as.obj) {
            auto* ev = static_cast<HxEnumVal*>(subj.as.obj);
            if (!en.empty() && ev->enum_name != en) { hx_assign_out(out, hx_bool(false)); return; }
            bool vMatch = (ev->variant_name == vn) ||
                          (vn == "Erreur" && ev->enum_name == "Resultat" && ev->variant_name == "Echec");
            if (!vMatch) { hx_assign_out(out, hx_bool(false)); return; }
            if (reqArity >= 0 && static_cast<int64_t>(ev->payload.size()) != reqArity) {
                hx_assign_out(out, hx_bool(false)); return;
            }
            hx_assign_out(out, hx_bool(true));
            return;
        }
        if (subj.kind == HX_ERREUR && subj.as.obj && en.empty()) {
            auto* er = static_cast<HxError*>(subj.as.obj);
            if (vn == "Erreur" || vn == er->err_type) {
                hx_assign_out(out, hx_bool(reqArity < 0 || reqArity == 1));
                return;
            }
        }
        hx_assign_out(out, hx_bool(false));
        return;
    }
    if (fn == "__motif_champ") {
        if (argc < 2) { hx_assign_out(out, hx_nul()); return; }
        const HxVal& subj = args[0];
        int64_t idx = 0; hx_val_as_int(args[1], idx);
        if (subj.kind == HX_ENUM && subj.as.obj) {
            auto* ev = static_cast<HxEnumVal*>(subj.as.obj);
            if (idx >= 0 && static_cast<size_t>(idx) < ev->payload.size()) {
                HxVal v = ev->payload[static_cast<size_t>(idx)];
                hx_retain_val(v);
                hx_assign_out(out, v);
                return;
            }
        }
        if (subj.kind == HX_ERREUR && subj.as.obj && idx == 0) {
            hx_assign_out(out, hx_str_new(static_cast<HxError*>(subj.as.obj)->message));
            return;
        }
        hx_assign_out(out, hx_nul());
        return;
    }
    if (fn == "__motif_tuple") {
        if (argc < 2) { hx_assign_out(out, hx_bool(false)); return; }
        int64_t arity = 0; hx_val_as_int(args[1], arity);
        if (args[0].kind == HX_TUPLE && args[0].as.obj) {
            hx_assign_out(out, hx_bool(static_cast<int64_t>(static_cast<HxTuple*>(args[0].as.obj)->items.size()) == arity));
            return;
        }
        if (args[0].kind == HX_LISTE && args[0].as.obj) {
            hx_assign_out(out, hx_bool(static_cast<int64_t>(static_cast<HxList*>(args[0].as.obj)->items.size()) == arity));
            return;
        }
        hx_assign_out(out, hx_bool(false));
        return;
    }
    if (fn == "__fermer_ressource") {
        if (argc < 1) { hx_assign_out(out, hx_nul()); return; }
        const HxVal& v = args[0];
        if (v.kind == HX_CANAL && v.as.obj) {
            auto* ch = static_cast<HxChannelObj*>(v.as.obj);
            { std::lock_guard<std::mutex> lk(ch->mtx); ch->closed = true; }
            ch->cv.notify_all();
            ch->cv_not_full.notify_all();
        } else if (v.kind == HX_HANDLE && v.as.obj) {
            auto* h = static_cast<HxHandleObj*>(v.as.obj);
            if (h->on_method) {
                HxVal tmp = hx_nul();
                h->on_method(rt, h->native_ptr, h->type_tag.c_str(), "fermer", nullptr, 0, &tmp);
                hx_release_val(tmp);
                if (rt->has_exception) rt->clear_exc(rt);
            }
        } else if (v.kind == HX_OBJET && v.as.obj) {
            auto* o = static_cast<HxObject*>(v.as.obj);
            bool hasFermer = o->fields.count("fermer") > 0;
            if (!hasFermer && !o->is_module) {
                HxVal mfn = hx_nul();
                auto* gs = hx_gs(rt);
                std::lock_guard<std::mutex> lk(gs->mtx);
                hasFermer = lookup_class_method(gs, o->class_name, "fermer", mfn);
                hx_release_val(mfn);
            }
            if (hasFermer) {
                HxVal tmp = hx_nul();
                rt->method_call(rt, &v, "fermer", nullptr, 0, &tmp);
                hx_release_val(tmp);
            }
        } else if (v.kind == HX_SERVEUR && v.as.obj) {
            HxVal mod = hx_nul(), tmp = hx_nul();
            rt->get_stdlib(rt, "reseau", &mod);
            if (!rt->has_exception) {
                rt->method_call(rt, &mod, "fermer_serveur", &v, 1, &tmp);
            }
            hx_release_val(mod); hx_release_val(tmp);
            if (rt->has_exception) rt->clear_exc(rt);
        }
        hx_assign_out(out, hx_nul());
        return;
    }

    // Built-in Error constructors
    if (fn == "Erreur" || fn == "ErreurType" || fn == "ErreurValeur" || fn == "ErreurIndice" ||
        fn == "ErreurCle" || fn == "ErreurDivisionZero" || fn == "ErreurFichier" ||
        fn == "ErreurReseau" || fn == "ErreurSysteme" || fn == "ErreurFormat" ||
        fn == "ErreurAssertion" || fn == "ErreurAttribut" ||
        fn == "ErreurConfiguration" || fn == "ErreurSerialisation" ||
        fn == "ErreurCanal" || fn == "ErreurDelai" || fn == "ErreurEtat") {
        std::string msg = argc >= 1 ? hx_val_to_string(args[0]) : "";
        rt_make_error(rt, fn.c_str(), msg.c_str(), out);
        return;
    }

    // Class / struct constructor invocation if registered
    {
        auto* gs = hx_gs(rt);
        bool exists = false;
        bool isStruct = false;
        HxVal ctor = hx_nul();
        std::vector<std::string> fieldNames;
        {
            std::lock_guard<std::mutex> lk(gs->mtx);
            auto it = gs->classes.find(fn);
            if (it != gs->classes.end()) {
                exists = true;
                isStruct = it->second->is_struct;
                lookup_class_method(gs, fn, "constructeur", ctor);
                for (const auto& f : it->second->field_defaults) fieldNames.push_back(f.first);
            }
        }
        if (exists) {
            HxVal inst = hx_nul();
            rt_make_object(rt, fn.c_str(), &inst);
            if (ctor.kind == HX_FONCTION) {
                std::vector<HxVal> callArgs;
                callArgs.reserve(static_cast<size_t>(argc) + 1);
                callArgs.push_back(inst);
                for (int64_t i = 0; i < argc; ++i) callArgs.push_back(args[i]);
                HxVal ignored = hx_nul();
                rt_call_val(rt, &ctor, callArgs.data(), static_cast<int64_t>(callArgs.size()), &ignored);
                hx_release_val(ignored);
                hx_release_val(ctor);
                if (rt->has_exception) { hx_release_val(inst); return; }
            } else if (isStruct) {
                auto* o = static_cast<HxObject*>(inst.as.obj);
                for (int64_t i = 0; i < argc && static_cast<size_t>(i) < fieldNames.size(); ++i) {
                    rt_attr_set(rt, &inst, fieldNames[static_cast<size_t>(i)].c_str(), &args[i]);
                }
                (void)o;
            }
            hx_assign_out(out, inst);
            return;
        }
    }

    hx_raise(rt, "ErreurNom", "Fonction native ou classe inconnue : '" + fn + "'.");
}

// ============================================================================
// Built-in Type Methods (texte, liste, dictionnaire, ensemble, tuple)
// ============================================================================

bool hx_dispatch_builtin_method(HxRuntimeAPI* rt, const HxVal* obj, const char* name,
                                const HxVal* args, int64_t argc, HxVal* out) {
    std::string m = name ? name : "";

    // Méthode universelle .vers_texte() disponible sur tous les types HEXAL (3.0.2)
    if (m == "vers_texte") {
        if (argc != 0) {
            hx_raise(rt, "ErreurValeur", "vers_texte() ne prend aucun argument.");
            return true;
        }
        hx_assign_out(out, hx_str_new(hx_val_to_string(*obj, false)));
        return true;
    }

    if (obj->kind == HX_TEXTE) {
        const std::string& s = static_cast<HxString*>(obj->as.obj)->data;
        if (m == "longueur") { hx_assign_out(out, hx_int(static_cast<int64_t>(hexal::utf8Length(s)))); return true; }
        if (m == "majuscules") { hx_assign_out(out, hx_str_new(hexal::utf8ToUpper(s))); return true; }
        if (m == "minuscules") { hx_assign_out(out, hx_str_new(hexal::utf8ToLower(s))); return true; }
        if (m == "nettoyer") {
            size_t b = 0, e = s.size();
            while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
            while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
            hx_assign_out(out, hx_str_new(s.substr(b, e - b)));
            return true;
        }
        if (m == "nettoyer_gauche") {
            size_t b = 0; while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
            hx_assign_out(out, hx_str_new(s.substr(b))); return true;
        }
        if (m == "nettoyer_droite") {
            size_t e = s.size(); while (e > 0 && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
            hx_assign_out(out, hx_str_new(s.substr(0, e))); return true;
        }
        if (m == "contient") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "contient() attend 1 argument."); return true; }
            hx_assign_out(out, hx_bool(s.find(hx_val_to_string(args[0])) != std::string::npos));
            return true;
        }
        if (m == "commence_par") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "commence_par() attend 1 argument."); return true; }
            std::string p = hx_val_to_string(args[0]);
            hx_assign_out(out, hx_bool(s.size() >= p.size() && s.compare(0, p.size(), p) == 0));
            return true;
        }
        if (m == "finit_par") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "finit_par() attend 1 argument."); return true; }
            std::string p = hx_val_to_string(args[0]);
            hx_assign_out(out, hx_bool(s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0));
            return true;
        }
        if (m == "trouver") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "trouver() attend 1 argument."); return true; }
            std::string sub = hx_val_to_string(args[0]);
            size_t pos = s.find(sub);
            if (pos == std::string::npos) { hx_assign_out(out, hx_int(-1)); return true; }
            hx_assign_out(out, hx_int(static_cast<int64_t>(hexal::utf8Length(s.substr(0, pos)))));
            return true;
        }
        if (m == "remplacer") {
            if (argc != 2) { hx_raise(rt, "ErreurValeur", "remplacer() attend 2 arguments."); return true; }
            std::string oldS = hx_val_to_string(args[0]);
            std::string newS = hx_val_to_string(args[1]);
            if (oldS.empty()) { hx_assign_out(out, hx_str_new(s)); return true; }
            std::string res;
            size_t pos = 0;
            while (true) {
                size_t f = s.find(oldS, pos);
                if (f == std::string::npos) { res += s.substr(pos); break; }
                res += s.substr(pos, f - pos);
                res += newS;
                pos = f + oldS.size();
            }
            hx_assign_out(out, hx_str_new(res));
            return true;
        }
        if (m == "decouper") {
            std::string sep = argc >= 1 ? hx_val_to_string(args[0]) : " ";
            auto* l = new HxList();
            if (sep.empty()) {
                for (size_t i = 0; i < s.size(); ) {
                    size_t len = hexal::utf8CharLen(static_cast<unsigned char>(s[i]));
                    if (i + len > s.size()) len = s.size() - i;
                    l->items.push_back(hx_str_new(s.substr(i, len)));
                    i += len;
                }
            } else {
                size_t pos = 0;
                while (true) {
                    size_t f = s.find(sep, pos);
                    if (f == std::string::npos) { l->items.push_back(hx_str_new(s.substr(pos))); break; }
                    l->items.push_back(hx_str_new(s.substr(pos, f - pos)));
                    pos = f + sep.size();
                }
            }
            hx_assign_out(out, hx_make_obj_val(l));
            return true;
        }
        if (m == "joindre") {
            if (argc != 1 || args[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "joindre() attend une liste."); return true; }
            auto* l = static_cast<HxList*>(args[0].as.obj);
            std::string res;
            for (size_t i = 0; i < l->items.size(); ++i) {
                if (i) res += s;
                res += hx_val_to_string(l->items[i], false);
            }
            hx_assign_out(out, hx_str_new(res));
            return true;
        }
        if (m == "caracteres") {
            auto* l = new HxList();
            for (size_t i = 0; i < s.size(); ) {
                size_t len = hexal::utf8CharLen(static_cast<unsigned char>(s[i]));
                if (i + len > s.size()) len = s.size() - i;
                l->items.push_back(hx_str_new(s.substr(i, len)));
                i += len;
            }
            hx_assign_out(out, hx_make_obj_val(l));
            return true;
        }
        if (m == "inverser") {
            rt_builtin_call(rt, "inverser", obj, 1, out);
            return true;
        }
        if (m == "est_numerique") {
            bool ok = !s.empty();
            for (char c : s) if (!std::isdigit(static_cast<unsigned char>(c))) { ok = false; break; }
            hx_assign_out(out, hx_bool(ok));
            return true;
        }
        if (m == "formater") {
            std::string res;
            int64_t nextIdx = 0;
            for (size_t i = 0; i < s.size(); ++i) {
                if (s[i] == '{' && i + 1 < s.size() && s[i + 1] == '}') {
                    if (nextIdx < argc) res += hx_val_to_string(args[nextIdx++], false);
                    ++i;
                } else {
                    res += s[i];
                }
            }
            hx_assign_out(out, hx_str_new(res));
            return true;
        }
    }

    if (obj->kind == HX_LISTE) {
        auto* l = static_cast<HxList*>(obj->as.obj);
        if (m == "longueur") { hx_assign_out(out, hx_int(static_cast<int64_t>(l->items.size()))); return true; }
        if (m == "ajouter") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "liste.ajouter() attend 1 argument."); return true; }
            HxVal c = args[0]; hx_retain_val(c); l->items.push_back(c);
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "inserer") {
            if (argc != 2) { hx_raise(rt, "ErreurValeur", "liste.inserer() attend 2 arguments."); return true; }
            int64_t idx = 0; hx_val_as_int(args[0], idx);
            if (idx < 0) idx = std::max<int64_t>(0, static_cast<int64_t>(l->items.size()) + idx);
            if (idx > static_cast<int64_t>(l->items.size())) idx = static_cast<int64_t>(l->items.size());
            HxVal c = args[1]; hx_retain_val(c);
            l->items.insert(l->items.begin() + static_cast<ptrdiff_t>(idx), c);
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "retirer") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "liste.retirer() attend 1 argument."); return true; }
            int64_t idx = 0; hx_val_as_int(args[0], idx);
            int64_t sz = static_cast<int64_t>(l->items.size());
            if (idx < 0) idx += sz;
            if (idx < 0 || idx >= sz) { hx_raise(rt, "ErreurIndice", "Indice hors limites dans retirer()."); return true; }
            HxVal v = l->items[static_cast<size_t>(idx)];
            l->items.erase(l->items.begin() + static_cast<ptrdiff_t>(idx));
            hx_assign_out(out, v); return true;
        }
        if (m == "depiler") {
            if (l->items.empty()) { hx_raise(rt, "ErreurIndice", "Impossible de dépiler une liste vide."); return true; }
            HxVal v = l->items.back();
            l->items.pop_back();
            hx_assign_out(out, v); return true;
        }
        if (m == "supprimer") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "liste.supprimer() attend 1 argument."); return true; }
            for (auto it = l->items.begin(); it != l->items.end(); ++it) {
                if (hx_val_equals(*it, args[0])) {
                    hx_release_val(*it); l->items.erase(it);
                    hx_assign_out(out, hx_bool(true)); return true;
                }
            }
            hx_assign_out(out, hx_bool(false)); return true;
        }
        if (m == "contient") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "liste.contient() attend 1 argument."); return true; }
            bool found = false;
            for (const auto& x : l->items) if (hx_val_equals(x, args[0])) { found = true; break; }
            hx_assign_out(out, hx_bool(found)); return true;
        }
        if (m == "indice") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "liste.indice() attend 1 argument."); return true; }
            for (size_t i = 0; i < l->items.size(); ++i)
                if (hx_val_equals(l->items[i], args[0])) { hx_assign_out(out, hx_int(static_cast<int64_t>(i))); return true; }
            hx_assign_out(out, hx_int(-1)); return true;
        }
        if (m == "vider") {
            for (auto& x : l->items) hx_release_val(x);
            l->items.clear();
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "copier") {
            auto* cpy = new HxList();
            for (const auto& x : l->items) { HxVal c = x; hx_retain_val(c); cpy->items.push_back(c); }
            hx_assign_out(out, hx_make_obj_val(cpy)); return true;
        }
        if (m == "inverser") {
            std::reverse(l->items.begin(), l->items.end());
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "trier") {
            if (argc == 0) {
                std::stable_sort(l->items.begin(), l->items.end(), [&](const HxVal& a, const HxVal& b) {
                    if (rt->has_exception) return false;
                    return hx_val_compare(rt, a, b) < 0;
                });
            } else {
                HxVal cmp = args[0];
                std::stable_sort(l->items.begin(), l->items.end(), [&](const HxVal& a, const HxVal& b) {
                    if (rt->has_exception) return false;
                    HxVal pair[2] = {a, b}; HxVal r = hx_nul();
                    rt_call_val(rt, &cmp, pair, 2, &r);
                    bool less = (r.kind == HX_BOOL) ? (r.as.i != 0) : (r.kind == HX_ENTIER ? r.as.i < 0 : r.as.f < 0);
                    hx_release_val(r);
                    return less;
                });
            }
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "joindre") {
            std::string sep = argc >= 1 ? hx_val_to_string(args[0]) : "";
            std::string res;
            for (size_t i = 0; i < l->items.size(); ++i) {
                if (i) res += sep;
                res += hx_val_to_string(l->items[i], false);
            }
            hx_assign_out(out, hx_str_new(res)); return true;
        }
        if (m == "filtrer") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "filtrer() attend une fonction."); return true; }
            auto* res = new HxList();
            for (const auto& x : l->items) {
                HxVal r = hx_nul();
                rt_call_val(rt, &args[0], &x, 1, &r);
                if (rt->has_exception) { hx_release_val(r); delete res; return true; }
                bool keep = hx_val_is_truthy(r);
                hx_release_val(r);
                if (keep) { HxVal c = x; hx_retain_val(c); res->items.push_back(c); }
            }
            hx_assign_out(out, hx_make_obj_val(res)); return true;
        }
        if (m == "transformer") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "transformer() attend une fonction."); return true; }
            auto* res = new HxList();
            for (const auto& x : l->items) {
                HxVal r = hx_nul();
                rt_call_val(rt, &args[0], &x, 1, &r);
                if (rt->has_exception) { hx_release_val(r); delete res; return true; }
                res->items.push_back(r);
            }
            hx_assign_out(out, hx_make_obj_val(res)); return true;
        }
        if (m == "reduire") {
            if (argc != 2) { hx_raise(rt, "ErreurValeur", "reduire() attend (fonction, valeur_initiale)."); return true; }
            HxVal acc = args[1]; hx_retain_val(acc);
            for (const auto& x : l->items) {
                HxVal pair[2] = {acc, x};
                HxVal next = hx_nul();
                rt_call_val(rt, &args[0], pair, 2, &next);
                hx_release_val(acc);
                if (rt->has_exception) { hx_release_val(next); return true; }
                acc = next;
            }
            hx_assign_out(out, acc); return true;
        }
    }

    if (obj->kind == HX_DICO) {
        auto* d = static_cast<HxDict*>(obj->as.obj);
        if (m == "longueur") { hx_assign_out(out, hx_int(static_cast<int64_t>(d->entries.size()))); return true; }
        if (m == "obtenir") {
            if (argc < 1 || argc > 2) { hx_raise(rt, "ErreurValeur", "dictionnaire.obtenir() attend 1 ou 2 arguments."); return true; }
            HxVal val = hx_nul();
            if (hx_dict_get(d, args[0], val)) { hx_assign_out(out, val); return true; }
            if (argc == 2) { HxVal def = args[1]; hx_retain_val(def); hx_assign_out(out, def); return true; }
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "contient") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "dictionnaire.contient() attend 1 argument."); return true; }
            hx_assign_out(out, hx_bool(hx_dict_has(d, args[0]))); return true;
        }
        if (m == "supprimer") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "dictionnaire.supprimer() attend 1 argument."); return true; }
            hx_assign_out(out, hx_bool(hx_dict_del(d, args[0]))); return true;
        }
        if (m == "cles") {
            auto* l = new HxList();
            for (const auto& kv : d->entries) { HxVal c = kv.first; hx_retain_val(c); l->items.push_back(c); }
            hx_assign_out(out, hx_make_obj_val(l)); return true;
        }
        if (m == "valeurs") {
            auto* l = new HxList();
            for (const auto& kv : d->entries) { HxVal c = kv.second; hx_retain_val(c); l->items.push_back(c); }
            hx_assign_out(out, hx_make_obj_val(l)); return true;
        }
        if (m == "paires") {
            auto* l = new HxList();
            for (const auto& kv : d->entries) {
                auto* t = new HxTuple();
                HxVal k = kv.first, v = kv.second; hx_retain_val(k); hx_retain_val(v);
                t->items.push_back(k); t->items.push_back(v);
                l->items.push_back(hx_make_obj_val(t));
            }
            hx_assign_out(out, hx_make_obj_val(l)); return true;
        }
        if (m == "fusionner") {
            if (argc != 1 || args[0].kind != HX_DICO) { hx_raise(rt, "ErreurType", "fusionner() attend un dictionnaire."); return true; }
            auto* other = static_cast<HxDict*>(args[0].as.obj);
            for (const auto& kv : other->entries) hx_dict_set(d, kv.first, kv.second);
            hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "copier") {
            auto* cpy = new HxDict();
            for (const auto& kv : d->entries) hx_dict_set(cpy, kv.first, kv.second);
            hx_assign_out(out, hx_make_obj_val(cpy)); return true;
        }
        if (m == "vider") {
            for (auto& kv : d->entries) { hx_release_val(kv.first); hx_release_val(kv.second); }
            d->entries.clear();
            hx_assign_out(out, hx_nul()); return true;
        }
    }

    if (obj->kind == HX_ENSEMBLE) {
        auto* s = static_cast<HxSet*>(obj->as.obj);
        if (m == "longueur") { hx_assign_out(out, hx_int(static_cast<int64_t>(s->items.size()))); return true; }
        if (m == "ajouter") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "ensemble.ajouter() attend 1 argument."); return true; }
            hx_set_add(s, args[0]); hx_assign_out(out, hx_nul()); return true;
        }
        if (m == "supprimer") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "ensemble.supprimer() attend 1 argument."); return true; }
            hx_assign_out(out, hx_bool(hx_set_del(s, args[0]))); return true;
        }
        if (m == "contient") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "ensemble.contient() attend 1 argument."); return true; }
            hx_assign_out(out, hx_bool(hx_set_has(s, args[0]))); return true;
        }
        if (m == "union") {
            if (argc != 1 || args[0].kind != HX_ENSEMBLE) { hx_raise(rt, "ErreurType", "union() attend un ensemble."); return true; }
            auto* res = new HxSet();
            for (const auto& x : s->items) hx_set_add(res, x);
            for (const auto& x : static_cast<HxSet*>(args[0].as.obj)->items) hx_set_add(res, x);
            hx_assign_out(out, hx_make_obj_val(res)); return true;
        }
        if (m == "intersection") {
            if (argc != 1 || args[0].kind != HX_ENSEMBLE) { hx_raise(rt, "ErreurType", "intersection() attend un ensemble."); return true; }
            auto* other = static_cast<HxSet*>(args[0].as.obj);
            auto* res = new HxSet();
            for (const auto& x : s->items) if (hx_set_has(other, x)) hx_set_add(res, x);
            hx_assign_out(out, hx_make_obj_val(res)); return true;
        }
        if (m == "difference") {
            if (argc != 1 || args[0].kind != HX_ENSEMBLE) { hx_raise(rt, "ErreurType", "difference() attend un ensemble."); return true; }
            auto* other = static_cast<HxSet*>(args[0].as.obj);
            auto* res = new HxSet();
            for (const auto& x : s->items) if (!hx_set_has(other, x)) hx_set_add(res, x);
            hx_assign_out(out, hx_make_obj_val(res)); return true;
        }
        if (m == "vider") {
            for (auto& x : s->items) hx_release_val(x);
            s->items.clear(); hx_assign_out(out, hx_nul()); return true;
        }
    }

    if (obj->kind == HX_TUPLE) {
        auto* t = static_cast<HxTuple*>(obj->as.obj);
        if (m == "longueur") { hx_assign_out(out, hx_int(static_cast<int64_t>(t->items.size()))); return true; }
        if (m == "contient") {
            if (argc != 1) { hx_raise(rt, "ErreurValeur", "tuple.contient() attend 1 argument."); return true; }
            bool found = false;
            for (const auto& x : t->items) if (hx_val_equals(x, args[0])) { found = true; break; }
            hx_assign_out(out, hx_bool(found)); return true;
        }
    }

    if (obj->kind == HX_ENUM && obj->as.obj) {
        auto* e = static_cast<HxEnumVal*>(obj->as.obj);
        bool isOk = (e->enum_name == "Resultat" && e->variant_name == "Succes");
        bool isErr = (e->enum_name == "Resultat" && (e->variant_name == "Echec" || e->variant_name == "Erreur"));
        bool isSome = (e->enum_name == "Option" && e->variant_name == "Quelque");
        bool isNone = (e->enum_name == "Option" && e->variant_name == "Aucun");

        if (m == "est_succes") { hx_assign_out(out, hx_bool(isOk)); return true; }
        if (m == "est_echec" || m == "est_erreur") { hx_assign_out(out, hx_bool(isErr)); return true; }
        if (m == "est_quelque") { hx_assign_out(out, hx_bool(isSome)); return true; }
        if (m == "est_aucun") { hx_assign_out(out, hx_bool(isNone)); return true; }
        if (m == "deballer") {
            if ((isOk || isSome) && !e->payload.empty()) {
                HxVal v = e->payload[0]; hx_retain_val(v); hx_assign_out(out, v);
                return true;
            }
            if (isErr && !e->payload.empty()) {
                hx_raise(rt, "ErreurValeur", "Impossible de déballer un Echec : " + hx_val_to_string(e->payload[0]));
            } else {
                hx_raise(rt, "ErreurValeur", "Impossible de déballer une valeur absente (" + e->enum_name + "." + e->variant_name + ").");
            }
            return true;
        }
        if (m == "attendre_valeur") {
            if ((isOk || isSome) && !e->payload.empty()) {
                HxVal v = e->payload[0]; hx_retain_val(v); hx_assign_out(out, v);
                return true;
            }
            std::string msg = argc >= 1 ? hx_val_to_string(args[0]) : "Valeur attendue mais absente.";
            hx_raise(rt, "ErreurValeur", msg);
            return true;
        }
        if (m == "deballer_ou") {
            if (argc < 1) { hx_raise(rt, "ErreurValeur", "deballer_ou(defaut) attend 1 argument."); return true; }
            if ((isOk || isSome) && !e->payload.empty()) {
                HxVal v = e->payload[0]; hx_retain_val(v); hx_assign_out(out, v);
            } else {
                HxVal v = args[0]; hx_retain_val(v); hx_assign_out(out, v);
            }
            return true;
        }
        if (m == "deballer_ou_calculer") {
            if (argc < 1 || args[0].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "deballer_ou_calculer() attend une fonction."); return true; }
            if ((isOk || isSome) && !e->payload.empty()) {
                HxVal v = e->payload[0]; hx_retain_val(v); hx_assign_out(out, v);
            } else {
                rt_call_val(rt, &args[0], nullptr, 0, out);
            }
            return true;
        }
        if (m == "deballer_erreur") {
            if (isErr && !e->payload.empty()) {
                HxVal v = e->payload[0]; hx_retain_val(v); hx_assign_out(out, v);
                return true;
            }
            hx_raise(rt, "ErreurValeur", "deballer_erreur() appelé sur une valeur qui n'est pas un Echec.");
            return true;
        }
        if (m == "transformer") {
            if (argc < 1 || args[0].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "transformer() attend une fonction."); return true; }
            if ((isOk || isSome) && !e->payload.empty()) {
                HxVal mapped = hx_nul();
                rt_call_val(rt, &args[0], &e->payload[0], 1, &mapped);
                if (rt->has_exception) { hx_release_val(mapped); return true; }
                rt_make_enum(rt, e->enum_name.c_str(), e->variant_name.c_str(), &mapped, 1, out);
                hx_release_val(mapped);
                return true;
            }
            HxVal selfCopy = *obj; hx_retain_val(selfCopy); hx_assign_out(out, selfCopy);
            return true;
        }
        if (m == "transformer_erreur") {
            if (argc < 1 || args[0].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "transformer_erreur() attend une fonction."); return true; }
            if (isErr && !e->payload.empty()) {
                HxVal mapped = hx_nul();
                rt_call_val(rt, &args[0], &e->payload[0], 1, &mapped);
                if (rt->has_exception) { hx_release_val(mapped); return true; }
                rt_make_enum(rt, "Resultat", "Echec", &mapped, 1, out);
                hx_release_val(mapped);
                return true;
            }
            HxVal selfCopy = *obj; hx_retain_val(selfCopy); hx_assign_out(out, selfCopy);
            return true;
        }
        if (m == "et_puis") {
            if (argc < 1 || args[0].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "et_puis() attend une fonction."); return true; }
            if ((isOk || isSome) && !e->payload.empty()) {
                rt_call_val(rt, &args[0], &e->payload[0], 1, out);
                return true;
            }
            HxVal selfCopy = *obj; hx_retain_val(selfCopy); hx_assign_out(out, selfCopy);
            return true;
        }
    }

    if (obj->kind == HX_CANAL && obj->as.obj) {
        auto* ch = static_cast<HxChannelObj*>(obj->as.obj);
        if (m == "envoyer") {
            if (argc < 1) { hx_raise(rt, "ErreurValeur", "canal.envoyer(valeur) attend 1 argument."); return true; }
            std::unique_lock<std::mutex> lk(ch->mtx);
            if (ch->closed) { hx_raise(rt, "ErreurCanal", "Impossible d'envoyer une valeur dans un canal fermé."); return true; }
            if (ch->capacity > 0) {
                ch->cv_not_full.wait(lk, [&] { return ch->queue.size() < ch->capacity || ch->closed; });
                if (ch->closed) { hx_raise(rt, "ErreurCanal", "Le canal a été fermé pendant l'attente d'envoi."); return true; }
            }
            HxVal v = args[0]; hx_retain_val(v); ch->queue.push_back(v);
            lk.unlock();
            ch->cv.notify_one();
            hx_assign_out(out, hx_nul());
            return true;
        }
        if (m == "essayer_envoyer") {
            if (argc < 1) { hx_raise(rt, "ErreurValeur", "canal.essayer_envoyer(valeur) attend 1 argument."); return true; }
            std::unique_lock<std::mutex> lk(ch->mtx);
            if (ch->closed || (ch->capacity > 0 && ch->queue.size() >= ch->capacity)) {
                hx_assign_out(out, hx_bool(false));
                return true;
            }
            HxVal v = args[0]; hx_retain_val(v); ch->queue.push_back(v);
            lk.unlock();
            ch->cv.notify_one();
            hx_assign_out(out, hx_bool(true));
            return true;
        }
        if (m == "recevoir") {
            std::unique_lock<std::mutex> lk(ch->mtx);
            ch->cv.wait(lk, [&] { return !ch->queue.empty() || ch->closed; });
            if (ch->queue.empty()) { hx_assign_out(out, hx_nul()); return true; }
            HxVal v = ch->queue.front();
            ch->queue.pop_front();
            lk.unlock();
            ch->cv_not_full.notify_one();
            hx_assign_out(out, v);
            return true;
        }
        if (m == "essayer_recevoir") {
            std::unique_lock<std::mutex> lk(ch->mtx);
            if (ch->queue.empty()) {
                rt_make_enum(rt, "Option", "Aucun", nullptr, 0, out);
                return true;
            }
            HxVal v = ch->queue.front();
            ch->queue.pop_front();
            lk.unlock();
            ch->cv_not_full.notify_one();
            rt_make_enum(rt, "Option", "Quelque", &v, 1, out);
            hx_release_val(v);
            return true;
        }
        if (m == "recevoir_delai") {
            int64_t ms = argc >= 1 ? rt_to_i64(rt, &args[0]) : 0;
            std::unique_lock<std::mutex> lk(ch->mtx);
            bool ready = ch->cv.wait_for(lk, std::chrono::milliseconds(ms), [&] { return !ch->queue.empty() || ch->closed; });
            if (!ready || ch->queue.empty()) {
                rt_make_enum(rt, "Option", "Aucun", nullptr, 0, out);
                return true;
            }
            HxVal v = ch->queue.front();
            ch->queue.pop_front();
            lk.unlock();
            ch->cv_not_full.notify_one();
            rt_make_enum(rt, "Option", "Quelque", &v, 1, out);
            hx_release_val(v);
            return true;
        }
        if (m == "fermer") {
            { std::lock_guard<std::mutex> lk(ch->mtx); ch->closed = true; }
            ch->cv.notify_all();
            ch->cv_not_full.notify_all();
            hx_assign_out(out, hx_nul());
            return true;
        }
        if (m == "est_ferme") {
            std::lock_guard<std::mutex> lk(ch->mtx);
            hx_assign_out(out, hx_bool(ch->closed));
            return true;
        }
        if (m == "taille") {
            std::lock_guard<std::mutex> lk(ch->mtx);
            hx_assign_out(out, hx_int(static_cast<int64_t>(ch->queue.size())));
            return true;
        }
        if (m == "capacite") {
            hx_assign_out(out, hx_int(static_cast<int64_t>(ch->capacity)));
            return true;
        }
        if (m == "est_vide") {
            std::lock_guard<std::mutex> lk(ch->mtx);
            hx_assign_out(out, hx_bool(ch->queue.empty()));
            return true;
        }
    }

    if (obj->kind == HX_TACHE) {
        auto* task = static_cast<HxTask*>(obj->as.obj);
        if (m == "attendre_delai") {
            int64_t ms = argc >= 1 ? rt_to_i64(rt, &args[0]) : 0;
            std::unique_lock<std::mutex> lk(task->mtx);
            bool done = task->cv.wait_for(lk, std::chrono::milliseconds(ms), [&]() { return task->finished; });
            if (!done) { hx_assign_out(out, hx_nul()); return true; }
            if (task->had_error) { rt->throw_val(rt, &task->error); return true; }
            HxVal r = task->result; hx_retain_val(r); hx_assign_out(out, r);
            return true;
        }
        if (m == "est_terminee") {
            std::lock_guard<std::mutex> lk(task->mtx);
            hx_assign_out(out, hx_bool(task->finished));
            return true;
        }
        if (m == "est_annulee") {
            hx_assign_out(out, hx_bool(task->cancelled.load()));
            return true;
        }
        if (m == "annuler") {
            task->cancelled.store(true);
            hx_assign_out(out, hx_bool(true));
            return true;
        }
        if (m == "attendre") {
            if (task->worker.joinable()) task->worker.join();
            std::lock_guard<std::mutex> lk(task->mtx);
            if (task->had_error) { rt->throw_val(rt, &task->error); return true; }
            HxVal r = task->result; hx_retain_val(r); hx_assign_out(out, r);
            return true;
        }
        if (m == "quand_termine") {
            if (argc < 1 || args[0].kind != HX_FONCTION) {
                hx_raise(rt, "ErreurType", "tache.quand_termine() attend une fonction."); return true;
            }
            bool alreadyDone = false;
            HxVal doneVal = hx_nul();
            {
                std::lock_guard<std::mutex> lk(task->mtx);
                if (task->finished && !task->had_error) {
                    alreadyDone = true;
                    doneVal = task->result;
                    hx_retain_val(doneVal);
                } else if (!task->finished) {
                    HxVal cb = args[0]; hx_retain_val(cb);
                    task->callbacks.push_back(cb);
                }
            }
            if (alreadyDone) {
                HxVal ig = hx_nul();
                rt->call_val(rt, &args[0], &doneVal, 1, &ig);
                hx_release_val(ig);
                hx_release_val(doneVal);
            }
            hx_assign_out(out, hx_nul());
            return true;
        }
    }

    return false;
}

// ============================================================================
// Stdlib Module Registry (Core + Pluggable Qt 6 / Native Extensions)
// ============================================================================

static void rt_get_stdlib(HxRuntimeAPI* rt, const char* mod_name, HxVal* out) {
    std::string mn = mod_name ? mod_name : "";
    auto* gs = hx_gs(rt);
    {
        std::lock_guard<std::mutex> lk(gs->mtx);
        auto it = gs->stdlib_modules.find(mn);
        if (it != gs->stdlib_modules.end()) {
            HxVal v = it->second;
            hx_retain_val(v);
            hx_assign_out(out, v);
            return;
        }
    }
    HxVal mod = hx_nul();
    if (mn == "math") mod = hx_build_mod_math(rt);
    else if (mn == "texte") mod = hx_build_mod_texte(rt);
    else if (mn == "fichiers") mod = hx_build_mod_fichiers(rt);
    else if (mn == "systeme") mod = hx_build_mod_systeme(rt);
    else if (mn == "journal") mod = hx_build_mod_journal(rt);
    else if (mn == "tests") mod = hx_build_mod_tests(rt);
    else if (mn == "reseau") mod = hx_build_mod_reseau(rt);
    else if (mn == "json") mod = hx_build_mod_json(rt);
    else if (mn == "regex") mod = hx_build_mod_regex(rt);
    else if (mn == "crypto") mod = hx_build_mod_crypto(rt);
    else if (mn == "compression") mod = hx_build_mod_compression(rt);
    else if (mn == "concurrence") mod = hx_build_mod_concurrence(rt);
    else if (mn == "temps") mod = hx_build_mod_temps(rt);
    else if (mn == "processus") mod = hx_build_mod_processus(rt);
    else if (mn == "ffi") mod = hx_build_mod_ffi(rt);
    else if (mn == "serveur") mod = hx_build_mod_serveur(rt);
    else if (mn == "auth") mod = hx_build_mod_auth(rt);
    else if (mn == "xml") mod = hx_build_mod_xml(rt);
    else if (mn == "ia") mod = hx_build_mod_ia(rt);
    else if (mn == "evenements") mod = hx_build_mod_evenements(rt);
    else if (mn == "configuration") mod = hx_build_mod_configuration(rt);
    else if (mn == "serialisation") mod = hx_build_mod_serialisation(rt);
    else if (hx_try_load_extension_module(rt, mn, mod)) {
        // Loaded dynamically from hexal_qt6.dll or registered native extension!
    } else if (mn == "presse_papiers") {
        mod = hx_build_mod_presse_papiers_fallback(rt);
    } else if (mn == "audio") {
        mod = hx_build_mod_audio_fallback(rt);
    } else {
        if (!rt->has_exception) {
            hx_raise(rt, "ErreurImport", "Module standard ou extension introuvable : '" + mn + "'. Vérifiez que hexal_qt6.dll est accessible pour les modules graphiques.");
        }
        return;
    }
    if (rt->has_exception) { hx_release_val(mod); return; }
    {
        std::lock_guard<std::mutex> lk(gs->mtx);
        hx_retain_val(mod);
        gs->stdlib_modules[mn] = mod;
    }
    hx_assign_out(out, mod);
}

// ============================================================================
// Runtime Lifecycle
// ============================================================================

extern "C" void hx_runtime_init(HxRuntimeAPI* rt, int argc, char** argv, uint64_t global_count) {
    hexal::initConsoleUtf8();
    std::memset(rt, 0, sizeof(HxRuntimeAPI));

    auto* gs = new HxGlobalState();
    for (int i = 0; i < argc; ++i) gs->cli_args.emplace_back(argv[i] ? argv[i] : "");
    gs->globals.resize(static_cast<size_t>(global_count), hx_nul());
    auto* tc = new HxThreadCtx();

    rt->has_exception = 0;
    rt->thread_ctx = tc;
    rt->rodata_base = nullptr;
    rt->global_state = gs;

    rt->retain = rt_retain;
    rt->release = rt_release;
    rt->copy_val = rt_copy_val;

    rt->make_str = rt_make_str;
    rt->make_list = rt_make_list;
    rt->make_dict = rt_make_dict;
    rt->make_kwargs = rt_make_kwargs;
    rt->make_tuple = rt_make_tuple;
    rt->make_set = rt_make_set;
    rt->make_closure = rt_make_closure;
    rt->make_enum = rt_make_enum;
    rt->make_object = rt_make_object;
    rt->make_error = rt_make_error;
    rt->make_cell = rt_make_cell;

    rt->global_get = rt_global_get;
    rt->global_set = rt_global_set;
    rt->capture_get = rt_capture_get;
    rt->capture_set = rt_capture_set;
    rt->cell_get = rt_cell_get;
    rt->cell_set = rt_cell_set;

    rt->op_add = rt_op_add;
    rt->op_sub = rt_op_sub;
    rt->op_mul = rt_op_mul;
    rt->op_div = rt_op_div;
    rt->op_floordiv = rt_op_floordiv;
    rt->op_mod = rt_op_mod;
    rt->op_pow = rt_op_pow;
    rt->op_neg = rt_op_neg;
    rt->op_not = rt_op_not;

    rt->op_eq = rt_op_eq;
    rt->op_neq = rt_op_neq;
    rt->op_lt = rt_op_lt;
    rt->op_le = rt_op_le;
    rt->op_gt = rt_op_gt;
    rt->op_ge = rt_op_ge;
    rt->op_in = rt_op_in;

    rt->to_bool = rt_to_bool;
    rt->to_i64 = rt_to_i64;
    rt->to_f64 = rt_to_f64;

    rt->index_get = rt_index_get;
    rt->index_set = rt_index_set;
    rt->slice_get = rt_slice_get;
    rt->iter_begin = rt_iter_begin;
    rt->iter_item = rt_iter_item;

    rt->attr_get = rt_attr_get;
    rt->attr_set = rt_attr_set;
    rt->method_call = rt_method_call;
    rt->call_val = rt_call_val;

    rt->register_class = rt_register_class;
    rt->register_method = rt_register_method;
    rt->register_field = rt_register_field;
    rt->super_call = rt_super_call;
    rt->is_instance = rt_is_instance;

    rt->frame_push = rt_frame_push;
    rt->frame_line = rt_frame_line;
    rt->frame_pop = rt_frame_pop;
    rt->throw_val = rt_throw_val;
    rt->catch_check = rt_catch_check;
    rt->get_exc = rt_get_exc;
    rt->clear_exc = rt_clear_exc;
    rt->restore_exc = rt_restore_exc;

    rt->builtin_call = rt_builtin_call;
    rt->get_stdlib = rt_get_stdlib;
    rt->format_str = rt_format_str;
    rt->print_unhandled_exc = rt_print_unhandled_exc;
}

extern "C" void hx_runtime_shutdown(HxRuntimeAPI* rt) {
    if (!rt) return;
    // 1. Release active exception & call frames first (ensures uncaught exceptions drop all references)
    if (auto* tc = hx_tc(rt)) {
        hx_release_val(tc->active_exception);
        tc->frames.clear();
        rt->has_exception = 0;
    }
    // 2. Release user globals, stdlib modules & class definitions BEFORE shutting down native plugins
    if (auto* gs = hx_gs(rt)) {
        for (auto& g : gs->globals) hx_release_val(g);
        gs->globals.clear();
        for (auto& kv : gs->stdlib_modules) hx_release_val(kv.second);
        gs->stdlib_modules.clear();
        gs->classes.clear();
    }
    // 3. Shut down native extensions (Qt 6 widgets/callbacks, 3D engine) so external ARC holds are dropped
    hx_extensions_shutdown();
    // 4. Reclaim any cyclic reference graphs (lists/dicts/objects/recursive closures) deterministically
    for (int pass = 0; pass < 4; ++pass) {
        if (hx_collect_cycles() == 0) break;
    }
    delete hx_tc(rt);
    delete hx_gs(rt);
    rt->thread_ctx = nullptr;
    rt->global_state = nullptr;
}
