// ============================================================================
// HEXAL 3.0.0 — Modular Optional 3D Graphics Engine (`hexal_3d.dll`)
// Real GPU OpenGL 3.3 Core (via Qt6::OpenGLWidgets) + Depth-Buffered Software
// Rasterizer for guaranteed headless/offscreen PNG capture + OBJ & glTF/GLB!
// Zero dependencies imposed on console or 2D GUI HEXAL applications.
// ============================================================================

#include "runtime/hx_gui_abi.h"

#include <QApplication>
#include <QByteArray>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLWidget>
#include <QPointer>
#include <QTimer>
#include <QVector2D>
#include <QVector3D>
#include <QVector4D>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace hx3d {

static const HxHostAPI* g_host = nullptr;
static QApplication* g_ownedApp = nullptr;
static int g_argc = 1;
static char g_arg0[] = "hexal3d";
static char* g_argv[] = { g_arg0, nullptr };

static QApplication* ensureApp() {
    if (auto* ex = qobject_cast<QApplication*>(QCoreApplication::instance())) return ex;
    if (!g_ownedApp) {
        g_ownedApp = new QApplication(g_argc, g_argv);
        g_ownedApp->setApplicationName("HEXAL 3D");
    }
    return g_ownedApp;
}

static std::string valToStr(const HxVal& v) {
    HxVal sv = hx_nul();
    g_host->val_to_str(&v, &sv);
    int64_t len = 0;
    const char* cs = g_host->get_str_cstr(&sv, &len);
    std::string r = cs ? std::string(cs, static_cast<size_t>(len)) : "";
    g_host->release(&sv);
    return r;
}

static HxVal makeStr(const std::string& s) {
    HxVal out = hx_nul();
    g_host->make_str(s.c_str(), static_cast<int64_t>(s.size()), &out);
    return out;
}

static std::string argStr(const HxVal* a, int64_t n, int64_t pos, const char* kw, const std::string& def = "") {
    HxVal v = hx_nul();
    if (!g_host->arg_get(a, n, pos, kw, &v)) return def;
    std::string r = valToStr(v);
    g_host->release(&v);
    return r;
}

static double argNum(const HxVal* a, int64_t n, int64_t pos, const char* kw, double def = 0.0) {
    HxVal v = hx_nul();
    if (!g_host->arg_get(a, n, pos, kw, &v)) return def;
    double r = def;
    g_host->val_to_double(&v, &r);
    g_host->release(&v);
    return r;
}

static int64_t argInt(const HxVal* a, int64_t n, int64_t pos, const char* kw, int64_t def = 0) {
    HxVal v = hx_nul();
    if (!g_host->arg_get(a, n, pos, kw, &v)) return def;
    int64_t r = def;
    g_host->val_to_int(&v, &r);
    g_host->release(&v);
    return r;
}

static bool argBool(const HxVal* a, int64_t n, int64_t pos, const char* kw, bool def = false) {
    HxVal v = hx_nul();
    if (!g_host->arg_get(a, n, pos, kw, &v)) return def;
    bool r = g_host->val_to_bool(&v) != 0;
    g_host->release(&v);
    return r;
}

static QVector3D argVec3(const HxVal* a, int64_t n, int64_t pos, const char* kw, QVector3D def) {
    HxVal v = hx_nul();
    if (!g_host->arg_get(a, n, pos, kw, &v)) return def;
    QVector3D res = def;
    if (v.kind == HX_LISTE && g_host->list_len(&v) >= 3) {
        double c[3] = {def.x(), def.y(), def.z()};
        for (int i = 0; i < 3; ++i) {
            HxVal it = hx_nul();
            if (g_host->list_get(&v, i, &it)) { g_host->val_to_double(&it, &c[i]); g_host->release(&it); }
        }
        res = QVector3D(static_cast<float>(c[0]), static_cast<float>(c[1]), static_cast<float>(c[2]));
    }
    g_host->release(&v);
    return res;
}

struct HxCb3D {
    HxRuntimeAPI* rt = nullptr;
    HxVal fn = hx_nul();
    HxCb3D(HxRuntimeAPI* r, HxVal f) : rt(r), fn(f) { if (g_host) g_host->retain(&fn); }
    ~HxCb3D() { if (g_host) g_host->release(&fn); }
    void call(const HxVal* args, int64_t argc) {
        if (!g_host || !rt || fn.kind != HX_FONCTION) return;
        HxVal out = hx_nul();
        g_host->call_callback(rt, &fn, args, argc, &out);
        g_host->release(&out);
    }
};

// ============================================================================
// 3D Geometry, Meshes, Materials, OBJ & glTF/GLB Loaders
// ============================================================================

struct Vertex3D {
    QVector3D pos;
    QVector3D normal;
    QVector2D uv;
};

struct Mesh3D {
    std::vector<Vertex3D> vertices;
    std::vector<uint32_t> indices;
};

struct Object3D {
    std::string nom = "objet";
    Mesh3D mesh;
    QVector3D position{0.0f, 0.0f, 0.0f};
    QVector3D rotation{0.0f, 0.0f, 0.0f}; // degrees
    QVector3D scale{1.0f, 1.0f, 1.0f};
    QVector3D rotSpeed{0.0f, 0.0f, 0.0f}; // deg/sec
    QColor color{"#579BFF"};
    float shininess = 32.0f;
    float metallic = 0.1f;
    QImage textureImg;
    bool visible = true;

    QMatrix4x4 modelMatrix() const {
        QMatrix4x4 m;
        m.translate(position);
        m.rotate(rotation.y(), 0, 1, 0);
        m.rotate(rotation.x(), 1, 0, 0);
        m.rotate(rotation.z(), 0, 0, 1);
        m.scale(scale);
        return m;
    }
};

struct Camera3D {
    QVector3D position{0.0f, 2.2f, 6.0f};
    QVector3D target{0.0f, 0.0f, 0.0f};
    QVector3D up{0.0f, 1.0f, 0.0f};
    float fov = 45.0f;
    float nearPlane = 0.1f;
    float farPlane = 200.0f;
    float yaw = 0.0f;
    float pitch = 20.0f;
    float distance = 6.4f;

    void syncFromOrbit() {
        float yr = yaw * 3.14159265f / 180.0f;
        float pr = std::clamp(pitch, -85.0f, 85.0f) * 3.14159265f / 180.0f;
        position = target + QVector3D(
            distance * std::cos(pr) * std::sin(yr),
            distance * std::sin(pr),
            distance * std::cos(pr) * std::cos(yr));
    }
    QMatrix4x4 viewMatrix() const {
        QMatrix4x4 v;
        v.lookAt(position, target, up);
        return v;
    }
    QMatrix4x4 projMatrix(float aspect) const {
        QMatrix4x4 p;
        p.perspective(fov, aspect > 0.01f ? aspect : 1.0f, nearPlane, farPlane);
        return p;
    }
};

struct Light3D {
    std::string type = "directionnelle";
    QVector3D position{4.0f, 8.0f, 6.0f};
    QColor color{"#ffffff"};
    float intensity = 1.0f;
};

struct Particle {
    QVector3D pos;
    QVector3D vel;
    float life = 1.0f;
};

struct ParticleSystem3D {
    std::vector<Particle> particles;
    QColor color{"#7dd3fc"};
    QVector3D origin{0.0f, 0.0f, 0.0f};
    float speed = 1.0f;

    void init(int count) {
        particles.clear();
        particles.reserve(static_cast<size_t>(std::max(1, count)));
        for (int i = 0; i < count; ++i) {
            float a = static_cast<float>(i) * 2.39996f;
            float r = 0.25f + 0.015f * static_cast<float>(i % 40);
            Particle p;
            p.pos = origin + QVector3D(std::cos(a) * r, static_cast<float>(i % 20) * 0.08f, std::sin(a) * r);
            p.vel = QVector3D(std::cos(a) * 0.35f * speed, (0.6f + 0.05f * static_cast<float>(i % 10)) * speed, std::sin(a) * 0.35f * speed);
            p.life = 0.5f + 0.05f * static_cast<float>(i % 30);
            particles.push_back(p);
        }
    }
    void step(float dt) {
        for (size_t i = 0; i < particles.size(); ++i) {
            auto& p = particles[i];
            p.pos += p.vel * dt;
            p.life -= dt;
            if (p.life <= 0.0f) {
                float a = static_cast<float>(i) * 2.39996f;
                p.pos = origin;
                p.vel = QVector3D(std::cos(a) * 0.4f * speed, (0.7f + 0.04f * static_cast<float>(i % 12)) * speed, std::sin(a) * 0.4f * speed);
                p.life = 1.5f;
            }
        }
    }
};

// --- Procedural Primitives ---

static Mesh3D buildCubeMesh(float sz) {
    float h = sz * 0.5f;
    Mesh3D m;
    auto addFace = [&](QVector3D n, QVector3D p0, QVector3D p1, QVector3D p2, QVector3D p3) {
        uint32_t base = static_cast<uint32_t>(m.vertices.size());
        m.vertices.push_back({p0, n, {0, 0}});
        m.vertices.push_back({p1, n, {1, 0}});
        m.vertices.push_back({p2, n, {1, 1}});
        m.vertices.push_back({p3, n, {0, 1}});
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    };
    addFace({0, 0, 1},  {-h, -h, h}, {h, -h, h}, {h, h, h}, {-h, h, h});
    addFace({0, 0, -1}, {h, -h, -h}, {-h, -h, -h}, {-h, h, -h}, {h, h, -h});
    addFace({1, 0, 0},  {h, -h, h}, {h, -h, -h}, {h, h, -h}, {h, h, h});
    addFace({-1, 0, 0}, {-h, -h, -h}, {-h, -h, h}, {-h, h, h}, {-h, h, -h});
    addFace({0, 1, 0},  {-h, h, h}, {h, h, h}, {h, h, -h}, {-h, h, -h});
    addFace({0, -1, 0}, {-h, -h, -h}, {h, -h, -h}, {h, -h, h}, {-h, -h, h});
    return m;
}

static Mesh3D buildSphereMesh(float radius, int segs) {
    segs = std::clamp(segs, 6, 48);
    int rings = std::max(4, segs / 2);
    Mesh3D m;
    const float PI = 3.14159265f;
    for (int y = 0; y <= rings; ++y) {
        float v = static_cast<float>(y) / static_cast<float>(rings);
        float phi = v * PI;
        for (int x = 0; x <= segs; ++x) {
            float u = static_cast<float>(x) / static_cast<float>(segs);
            float theta = u * 2.0f * PI;
            QVector3D n(std::sin(phi) * std::cos(theta), std::cos(phi), std::sin(phi) * std::sin(theta));
            m.vertices.push_back({n * radius, n.normalized(), {u, v}});
        }
    }
    int stride = segs + 1;
    for (int y = 0; y < rings; ++y) {
        for (int x = 0; x < segs; ++x) {
            uint32_t a = static_cast<uint32_t>(y * stride + x);
            uint32_t b = a + 1;
            uint32_t c = a + static_cast<uint32_t>(stride);
            uint32_t d = c + 1;
            m.indices.insert(m.indices.end(), {a, c, b, b, c, d});
        }
    }
    return m;
}

static Mesh3D buildPlaneMesh(float w, float d) {
    float hw = w * 0.5f, hd = d * 0.5f;
    Mesh3D m;
    QVector3D n(0, 1, 0);
    m.vertices = {
        {{-hw, 0, hd}, n, {0, 0}}, {{hw, 0, hd}, n, {1, 0}},
        {{hw, 0, -hd}, n, {1, 1}}, {{-hw, 0, -hd}, n, {0, 1}}
    };
    m.indices = {0, 1, 2, 0, 2, 3};
    return m;
}

static Mesh3D buildCylinderMesh(float r, float h, int segs) {
    segs = std::clamp(segs, 6, 48);
    Mesh3D m;
    float hh = h * 0.5f;
    const float PI = 3.14159265f;
    for (int i = 0; i < segs; ++i) {
        float a0 = static_cast<float>(i) * 2.0f * PI / static_cast<float>(segs);
        float a1 = static_cast<float>(i + 1) * 2.0f * PI / static_cast<float>(segs);
        QVector3D n0(std::cos(a0), 0, std::sin(a0));
        QVector3D n1(std::cos(a1), 0, std::sin(a1));
        uint32_t base = static_cast<uint32_t>(m.vertices.size());
        m.vertices.push_back({{n0.x() * r, -hh, n0.z() * r}, n0, {0, 0}});
        m.vertices.push_back({{n1.x() * r, -hh, n1.z() * r}, n1, {1, 0}});
        m.vertices.push_back({{n1.x() * r, hh, n1.z() * r}, n1, {1, 1}});
        m.vertices.push_back({{n0.x() * r, hh, n0.z() * r}, n0, {0, 1}});
        m.indices.insert(m.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return m;
}

// --- Real Wavefront .OBJ Loader ---

static bool loadObjMesh(const QString& path, Mesh3D& out, std::string& err) {
    std::ifstream f(path.toStdString(), std::ios::binary);
    if (!f) { err = "Impossible d'ouvrir le fichier OBJ : " + path.toStdString(); return false; }
    std::vector<QVector3D> pos, norm;
    std::vector<QVector2D> uvs;
    out.vertices.clear();
    out.indices.clear();
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string kw;
        iss >> kw;
        if (kw == "v") {
            float x = 0, y = 0, z = 0; iss >> x >> y >> z;
            pos.emplace_back(x, y, z);
        } else if (kw == "vn") {
            float x = 0, y = 1, z = 0; iss >> x >> y >> z;
            norm.emplace_back(QVector3D(x, y, z).normalized());
        } else if (kw == "vt") {
            float u = 0, v = 0; iss >> u >> v;
            uvs.emplace_back(u, v);
        } else if (kw == "f") {
            std::vector<uint32_t> faceVerts;
            std::string tok;
            while (iss >> tok) {
                int vi = 0, ti = 0, ni = 0;
                size_t s1 = tok.find('/');
                if (s1 == std::string::npos) {
                    vi = std::stoi(tok);
                } else {
                    vi = std::stoi(tok.substr(0, s1));
                    size_t s2 = tok.find('/', s1 + 1);
                    if (s2 == std::string::npos) {
                        if (s1 + 1 < tok.size()) ti = std::stoi(tok.substr(s1 + 1));
                    } else {
                        if (s2 > s1 + 1) ti = std::stoi(tok.substr(s1 + 1, s2 - s1 - 1));
                        if (s2 + 1 < tok.size()) ni = std::stoi(tok.substr(s2 + 1));
                    }
                }
                auto resolveIdx = [](int idx, size_t sz) -> int {
                    if (idx > 0) return idx - 1;
                    if (idx < 0) return static_cast<int>(sz) + idx;
                    return -1;
                };
                int pIdx = resolveIdx(vi, pos.size());
                int tIdx = resolveIdx(ti, uvs.size());
                int nIdx = resolveIdx(ni, norm.size());
                if (pIdx < 0 || static_cast<size_t>(pIdx) >= pos.size()) continue;
                Vertex3D v;
                v.pos = pos[static_cast<size_t>(pIdx)];
                v.uv = (tIdx >= 0 && static_cast<size_t>(tIdx) < uvs.size()) ? uvs[static_cast<size_t>(tIdx)] : QVector2D(0, 0);
                v.normal = (nIdx >= 0 && static_cast<size_t>(nIdx) < norm.size()) ? norm[static_cast<size_t>(nIdx)] : QVector3D(0, 1, 0);
                faceVerts.push_back(static_cast<uint32_t>(out.vertices.size()));
                out.vertices.push_back(v);
            }
            for (size_t i = 1; i + 1 < faceVerts.size(); ++i) {
                uint32_t i0 = faceVerts[0], i1 = faceVerts[i], i2 = faceVerts[i + 1];
                if (norm.empty()) {
                    QVector3D fn = QVector3D::crossProduct(
                        out.vertices[i1].pos - out.vertices[i0].pos,
                        out.vertices[i2].pos - out.vertices[i0].pos).normalized();
                    if (!fn.isNull()) {
                        out.vertices[i0].normal = out.vertices[i1].normal = out.vertices[i2].normal = fn;
                    }
                }
                out.indices.insert(out.indices.end(), {i0, i1, i2});
            }
        }
    }
    if (out.indices.empty()) { err = "Le fichier OBJ ne contient aucune géométrie triangulaire."; return false; }
    return true;
}

// --- Real glTF 2.0 (.gltf & binary .glb) Loader ---

static bool loadGltfOrGlbMesh(const QString& path, Mesh3D& out, std::string& err) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) { err = "Impossible d'ouvrir le fichier glTF/GLB : " + path.toStdString(); return false; }
    QByteArray raw = file.readAll();
    QByteArray jsonBytes, glbBin;

    if (raw.size() >= 20 && raw.left(4) == "glTF") {
        // Binary GLB container (header: magic[4], version[4], length[4])
        int offset = 12;
        while (offset + 8 <= raw.size()) {
            uint32_t chunkLen = 0, chunkType = 0;
            std::memcpy(&chunkLen, raw.constData() + offset, 4);
            std::memcpy(&chunkType, raw.constData() + offset + 4, 4);
            offset += 8;
            if (offset + static_cast<int>(chunkLen) > raw.size()) break;
            if (chunkType == 0x4E4F534A) jsonBytes = raw.mid(offset, static_cast<int>(chunkLen)); // JSON
            else if (chunkType == 0x004E4942) glbBin = raw.mid(offset, static_cast<int>(chunkLen)); // BIN
            offset += static_cast<int>(chunkLen);
        }
    } else {
        jsonBytes = raw;
    }

    QJsonParseError jerr{};
    QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        err = "glTF JSON invalide : " + jerr.errorString().toStdString();
        return false;
    }
    QJsonObject root = doc.object();
    QJsonArray buffers = root["buffers"].toArray();
    QJsonArray bufferViews = root["bufferViews"].toArray();
    QJsonArray accessors = root["accessors"].toArray();
    QJsonArray meshes = root["meshes"].toArray();

    // Load all buffers (GLB embedded, data: URI base64, or external .bin)
    std::vector<QByteArray> binData;
    QString baseDir = QFileInfo(path).absolutePath();
    for (int i = 0; i < buffers.size(); ++i) {
        QJsonObject b = buffers[i].toObject();
        QString uri = b["uri"].toString();
        if (uri.isEmpty() && !glbBin.isEmpty()) {
            binData.push_back(glbBin);
        } else if (uri.startsWith("data:")) {
            int comma = uri.indexOf(',');
            binData.push_back(comma >= 0 ? QByteArray::fromBase64(uri.mid(comma + 1).toUtf8()) : QByteArray());
        } else if (!uri.isEmpty()) {
            QFile bf(baseDir + "/" + uri);
            binData.push_back(bf.open(QIODevice::ReadOnly) ? bf.readAll() : QByteArray());
        } else {
            binData.emplace_back();
        }
    }

    auto readAccessorSpan = [&](int accIdx, const uint8_t*& ptr, int& count, int& compType, int& stride) -> bool {
        if (accIdx < 0 || accIdx >= accessors.size()) return false;
        QJsonObject acc = accessors[accIdx].toObject();
        int bvIdx = acc["bufferView"].toInt(-1);
        if (bvIdx < 0 || bvIdx >= bufferViews.size()) return false;
        QJsonObject bv = bufferViews[bvIdx].toObject();
        int bufIdx = bv["buffer"].toInt(0);
        if (bufIdx < 0 || static_cast<size_t>(bufIdx) >= binData.size()) return false;
        int byteOff = bv["byteOffset"].toInt(0) + acc["byteOffset"].toInt(0);
        count = acc["count"].toInt(0);
        compType = acc["componentType"].toInt(5126);
        int compSize = (compType == 5126 || compType == 5125) ? 4 : (compType == 5123 || compType == 5122 ? 2 : 1);
        QString tstr = acc["type"].toString("SCALAR");
        int comps = (tstr == "VEC3") ? 3 : (tstr == "VEC2" ? 2 : (tstr == "VEC4" ? 4 : 1));
        stride = bv["byteStride"].toInt(comps * compSize);
        if (byteOff < 0 || byteOff + (count > 0 ? (count - 1) * stride + comps * compSize : 0) > binData[static_cast<size_t>(bufIdx)].size()) return false;
        ptr = reinterpret_cast<const uint8_t*>(binData[static_cast<size_t>(bufIdx)].constData()) + byteOff;
        return true;
    };

    out.vertices.clear();
    out.indices.clear();
    for (int mi = 0; mi < meshes.size(); ++mi) {
        QJsonArray prims = meshes[mi].toObject()["primitives"].toArray();
        for (int pi = 0; pi < prims.size(); ++pi) {
            QJsonObject prim = prims[pi].toObject();
            QJsonObject attrs = prim["attributes"].toObject();
            const uint8_t *pPtr = nullptr, *nPtr = nullptr, *uPtr = nullptr;
            int pCnt = 0, pCT = 0, pStr = 0, nCnt = 0, nCT = 0, nStr = 0, uCnt = 0, uCT = 0, uStr = 0;
            if (!readAccessorSpan(attrs["POSITION"].toInt(-1), pPtr, pCnt, pCT, pStr) || pCT != 5126) continue;
            bool hasN = attrs.contains("NORMAL") && readAccessorSpan(attrs["NORMAL"].toInt(-1), nPtr, nCnt, nCT, nStr) && nCT == 5126;
            bool hasU = attrs.contains("TEXCOORD_0") && readAccessorSpan(attrs["TEXCOORD_0"].toInt(-1), uPtr, uCnt, uCT, uStr) && uCT == 5126;

            uint32_t baseVert = static_cast<uint32_t>(out.vertices.size());
            for (int i = 0; i < pCnt; ++i) {
                float p3[3]{}, n3[3] = {0, 1, 0}, uv2[2]{};
                std::memcpy(p3, pPtr + i * pStr, 12);
                if (hasN && i < nCnt) std::memcpy(n3, nPtr + i * nStr, 12);
                if (hasU && i < uCnt) std::memcpy(uv2, uPtr + i * uStr, 8);
                out.vertices.push_back({{p3[0], p3[1], p3[2]}, QVector3D(n3[0], n3[1], n3[2]).normalized(), {uv2[0], uv2[1]}});
            }
            if (prim.contains("indices")) {
                const uint8_t* iPtr = nullptr;
                int iCnt = 0, iCT = 0, iStr = 0;
                if (readAccessorSpan(prim["indices"].toInt(-1), iPtr, iCnt, iCT, iStr)) {
                    for (int i = 0; i < iCnt; ++i) {
                        uint32_t idx = 0;
                        if (iCT == 5123) { uint16_t v = 0; std::memcpy(&v, iPtr + i * iStr, 2); idx = v; }
                        else if (iCT == 5125) { std::memcpy(&idx, iPtr + i * iStr, 4); }
                        else if (iCT == 5121) { idx = *(iPtr + i * iStr); }
                        out.indices.push_back(baseVert + idx);
                    }
                }
            } else {
                for (int i = 0; i < pCnt; ++i) out.indices.push_back(baseVert + static_cast<uint32_t>(i));
            }
        }
    }
    if (out.indices.empty()) { err = "Aucun maillage triangulaire trouvé dans le fichier glTF/GLB."; return false; }
    return true;
}

// ============================================================================
// Software Depth-Buffered 3D Rasterizer (for guaranteed offscreen PNG capture!)
// ============================================================================

static QImage renderSoftwareFrame(int W, int H, const QColor& bg, const Camera3D& cam,
                                  const std::vector<std::shared_ptr<Object3D>>& objects,
                                  const std::vector<std::shared_ptr<Light3D>>& lights,
                                  const std::vector<std::shared_ptr<ParticleSystem3D>>& particles) {
    W = std::max(32, W); H = std::max(32, H);
    QImage img(W, H, QImage::Format_ARGB32);
    img.fill(bg);
    std::vector<float> zbuf(static_cast<size_t>(W * H), std::numeric_limits<float>::infinity());

    QMatrix4x4 view = cam.viewMatrix();
    QMatrix4x4 proj = cam.projMatrix(static_cast<float>(W) / static_cast<float>(H));
    QMatrix4x4 vp = proj * view;

    QVector3D lightDir(0.5f, 0.85f, 0.6f);
    QColor lightCol(255, 255, 255);
    float lightInt = 1.0f;
    if (!lights.empty()) {
        lightDir = lights[0]->position.normalized();
        lightCol = lights[0]->color;
        lightInt = lights[0]->intensity;
    }

    auto setPixel = [&](int x, int y, float z, QRgb col) {
        if (x < 0 || x >= W || y < 0 || y >= H) return;
        size_t idx = static_cast<size_t>(y * W + x);
        if (z < zbuf[idx]) {
            zbuf[idx] = z;
            img.setPixel(x, y, col);
        }
    };

    for (const auto& obj : objects) {
        if (!obj || !obj->visible) continue;
        QMatrix4x4 model = obj->modelMatrix();
        QMatrix4x4 mvp = vp * model;
        QMatrix3x3 normMat = model.normalMatrix();

        const auto& verts = obj->mesh.vertices;
        const auto& idxs = obj->mesh.indices;
        for (size_t i = 0; i + 2 < idxs.size(); i += 3) {
            const auto& v0 = verts[idxs[i]];
            const auto& v1 = verts[idxs[i + 1]];
            const auto& v2 = verts[idxs[i + 2]];

            QVector4D c0 = mvp * QVector4D(v0.pos, 1.0f);
            QVector4D c1 = mvp * QVector4D(v1.pos, 1.0f);
            QVector4D c2 = mvp * QVector4D(v2.pos, 1.0f);
            if (c0.w() <= 0.05f || c1.w() <= 0.05f || c2.w() <= 0.05f) continue;

            QVector3D ndc0(c0.x() / c0.w(), c0.y() / c0.w(), c0.z() / c0.w());
            QVector3D ndc1(c1.x() / c1.w(), c1.y() / c1.w(), c1.z() / c1.w());
            QVector3D ndc2(c2.x() / c2.w(), c2.y() / c2.w(), c2.z() / c2.w());

            QVector3D s0((ndc0.x() * 0.5f + 0.5f) * W, (0.5f - ndc0.y() * 0.5f) * H, ndc0.z());
            QVector3D s1((ndc1.x() * 0.5f + 0.5f) * W, (0.5f - ndc1.y() * 0.5f) * H, ndc1.z());
            QVector3D s2((ndc2.x() * 0.5f + 0.5f) * W, (0.5f - ndc2.y() * 0.5f) * H, ndc2.z());

            float area = (s1.x() - s0.x()) * (s2.y() - s0.y()) - (s2.x() - s0.x()) * (s1.y() - s0.y());
            if (std::fabs(area) < 0.001f) continue;

            // Compute Blinn-Phong shading for triangle
            auto mulN = [&](const QVector3D& n) {
                return QVector3D(
                    normMat(0, 0) * n.x() + normMat(0, 1) * n.y() + normMat(0, 2) * n.z(),
                    normMat(1, 0) * n.x() + normMat(1, 1) * n.y() + normMat(1, 2) * n.z(),
                    normMat(2, 0) * n.x() + normMat(2, 1) * n.y() + normMat(2, 2) * n.z()).normalized();
            };
            QVector3D wn = (mulN(v0.normal) + mulN(v1.normal) + mulN(v2.normal)).normalized();
            float diff = std::max(0.0f, QVector3D::dotProduct(wn, lightDir)) * lightInt;
            float shade = std::clamp(0.24f + 0.76f * diff, 0.0f, 1.0f);

            int minX = std::max(0, static_cast<int>(std::floor(std::min({s0.x(), s1.x(), s2.x()}))));
            int maxX = std::min(W - 1, static_cast<int>(std::ceil(std::max({s0.x(), s1.x(), s2.x()}))));
            int minY = std::max(0, static_cast<int>(std::floor(std::min({s0.y(), s1.y(), s2.y()}))));
            int maxY = std::min(H - 1, static_cast<int>(std::ceil(std::max({s0.y(), s1.y(), s2.y()}))));

            bool hasTex = !obj->textureImg.isNull();
            for (int y = minY; y <= maxY; ++y) {
                for (int x = minX; x <= maxX; ++x) {
                    float px = static_cast<float>(x) + 0.5f, py = static_cast<float>(y) + 0.5f;
                    float w0 = ((s1.x() - px) * (s2.y() - py) - (s2.x() - px) * (s1.y() - py)) / area;
                    float w1 = ((s2.x() - px) * (s0.y() - py) - (s0.x() - px) * (s2.y() - py)) / area;
                    float w2 = 1.0f - w0 - w1;
                    if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
                    float z = w0 * s0.z() + w1 * s1.z() + w2 * s2.z();
                    if (z < -1.0f || z > 1.0f) continue;

                    QColor base = obj->color;
                    if (hasTex) {
                        float u = std::clamp(w0 * v0.uv.x() + w1 * v1.uv.x() + w2 * v2.uv.x(), 0.0f, 1.0f);
                        float v = std::clamp(w0 * v0.uv.y() + w1 * v1.uv.y() + w2 * v2.uv.y(), 0.0f, 1.0f);
                        base = obj->textureImg.pixelColor(
                            std::min(obj->textureImg.width() - 1, static_cast<int>(u * obj->textureImg.width())),
                            std::min(obj->textureImg.height() - 1, static_cast<int>(v * obj->textureImg.height())));
                    }
                    int r = std::clamp(static_cast<int>(base.red() * shade * (lightCol.red() / 255.0f)), 0, 255);
                    int g = std::clamp(static_cast<int>(base.green() * shade * (lightCol.green() / 255.0f)), 0, 255);
                    int b = std::clamp(static_cast<int>(base.blue() * shade * (lightCol.blue() / 255.0f)), 0, 255);
                    setPixel(x, y, z, qRgb(r, g, b));
                }
            }
        }
    }

    // Render particles as bright depth-tested sprites
    for (const auto& ps : particles) {
        if (!ps) continue;
        QRgb pcol = ps->color.rgb();
        for (const auto& pt : ps->particles) {
            QVector4D c = vp * QVector4D(pt.pos, 1.0f);
            if (c.w() <= 0.05f) continue;
            float nx = c.x() / c.w(), ny = c.y() / c.w(), nz = c.z() / c.w();
            int sx = static_cast<int>((nx * 0.5f + 0.5f) * W);
            int sy = static_cast<int>((0.5f - ny * 0.5f) * H);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    setPixel(sx + dx, sy + dy, nz, pcol);
        }
    }
    return img;
}

// ============================================================================
// GPU OpenGL 3.3 Core Interactive QOpenGLWidget
// ============================================================================

class Hx3DWidget : public QOpenGLWidget, protected QOpenGLFunctions {
public:
    QColor bgColor{"#0d1220"};
    std::shared_ptr<Camera3D> camera = std::make_shared<Camera3D>();
    std::vector<std::shared_ptr<Object3D>> objects;
    std::vector<std::shared_ptr<Light3D>> lights;
    std::vector<std::shared_ptr<ParticleSystem3D>> particles;
    std::shared_ptr<HxCb3D> onUpdate;
    std::shared_ptr<HxCb3D> onKey;
    bool orbitControls = true;
    bool glReady = false;
    int64_t framesRendered = 0;

    explicit Hx3DWidget(QWidget* parent = nullptr) : QOpenGLWidget(parent) {
        setFocusPolicy(Qt::StrongFocus);
        lights.push_back(std::make_shared<Light3D>());
        timer_ = new QTimer(this);
        connect(timer_, &QTimer::timeout, this, [this]() {
            stepSimulation(0.016f);
            update();
        });
        timer_->start(16);
    }

    ~Hx3DWidget() override {
        if (glReady) {
            makeCurrent();
            delete program_;
            doneCurrent();
        }
    }

    void stepSimulation(float dt) {
        for (auto& o : objects) {
            if (o && !o->rotSpeed.isNull()) o->rotation += o->rotSpeed * dt;
        }
        for (auto& ps : particles) {
            if (ps) ps->step(dt);
        }
        if (onUpdate) {
            HxVal a = hx_float(dt);
            onUpdate->call(&a, 1);
        }
        ++framesRendered;
    }

    QImage captureFrame() {
        if (glReady && isVisible() && context() && context()->isValid()) {
            QImage fb = grabFramebuffer();
            if (!fb.isNull()) return fb;
        }
        return renderSoftwareFrame(std::max(width(), 640), std::max(height(), 400),
                                   bgColor, *camera, objects, lights, particles);
    }

protected:
    void initializeGL() override {
        initializeOpenGLFunctions();
        glEnable(GL_DEPTH_TEST);
        program_ = new QOpenGLShaderProgram(this);
        const char* vs =
            "attribute vec3 aPos;\n"
            "attribute vec3 aNorm;\n"
            "uniform mat4 uMVP;\n"
            "uniform mat4 uModel;\n"
            "varying vec3 vNorm;\n"
            "void main() {\n"
            "  vNorm = normalize(mat3(uModel) * aNorm);\n"
            "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
            "}\n";
        const char* fs =
            "varying vec3 vNorm;\n"
            "uniform vec3 uColor;\n"
            "uniform vec3 uLightDir;\n"
            "uniform vec3 uLightCol;\n"
            "uniform float uLightInt;\n"
            "void main() {\n"
            "  float diff = max(dot(normalize(vNorm), normalize(uLightDir)), 0.0) * uLightInt;\n"
            "  vec3 col = uColor * uLightCol * (0.24 + 0.76 * diff);\n"
            "  gl_FragColor = vec4(col, 1.0);\n"
            "}\n";
        if (program_->addShaderFromSourceCode(QOpenGLShader::Vertex, vs) &&
            program_->addShaderFromSourceCode(QOpenGLShader::Fragment, fs) &&
            program_->link()) {
            glReady = true;
        }
    }

    void resizeGL(int w, int h) override {
        if (glReady) glViewport(0, 0, std::max(1, w), std::max(1, h));
    }

    void paintGL() override {
        if (!glReady) return;
        glClearColor(bgColor.redF(), bgColor.greenF(), bgColor.blueF(), 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        QMatrix4x4 view = camera->viewMatrix();
        QMatrix4x4 proj = camera->projMatrix(static_cast<float>(std::max(1, width())) / static_cast<float>(std::max(1, height())));
        QMatrix4x4 vp = proj * view;

        QVector3D ldir(0.5f, 0.85f, 0.6f);
        QVector3D lcol(1.0f, 1.0f, 1.0f);
        float lint = 1.0f;
        if (!lights.empty()) {
            ldir = lights[0]->position.normalized();
            lcol = QVector3D(lights[0]->color.redF(), lights[0]->color.greenF(), lights[0]->color.blueF());
            lint = lights[0]->intensity;
        }

        program_->bind();
        program_->setUniformValue("uLightDir", ldir);
        program_->setUniformValue("uLightCol", lcol);
        program_->setUniformValue("uLightInt", lint);
        int locPos = program_->attributeLocation("aPos");
        int locNorm = program_->attributeLocation("aNorm");
        program_->enableAttributeArray(locPos);
        program_->enableAttributeArray(locNorm);

        for (const auto& obj : objects) {
            if (!obj || !obj->visible || obj->mesh.indices.empty()) continue;
            QMatrix4x4 model = obj->modelMatrix();
            program_->setUniformValue("uModel", model);
            program_->setUniformValue("uMVP", vp * model);
            program_->setUniformValue("uColor", QVector3D(obj->color.redF(), obj->color.greenF(), obj->color.blueF()));
            program_->setAttributeArray(locPos, GL_FLOAT, &obj->mesh.vertices[0].pos, 3, sizeof(Vertex3D));
            program_->setAttributeArray(locNorm, GL_FLOAT, &obj->mesh.vertices[0].normal, 3, sizeof(Vertex3D));
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(obj->mesh.indices.size()), GL_UNSIGNED_INT, obj->mesh.indices.data());
        }

        program_->disableAttributeArray(locPos);
        program_->disableAttributeArray(locNorm);
        program_->release();
    }

    void mousePressEvent(QMouseEvent* e) override {
        lastPos_ = e->pos();
        dragging_ = true;
    }
    void mouseReleaseEvent(QMouseEvent*) override { dragging_ = false; }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (!orbitControls || !dragging_) return;
        QPoint d = e->pos() - lastPos_;
        lastPos_ = e->pos();
        camera->yaw -= static_cast<float>(d.x()) * 0.5f;
        camera->pitch += static_cast<float>(d.y()) * 0.4f;
        camera->syncFromOrbit();
        update();
    }
    void wheelEvent(QWheelEvent* e) override {
        if (!orbitControls) return;
        camera->distance = std::clamp(camera->distance - static_cast<float>(e->angleDelta().y()) * 0.005f, 1.2f, 80.0f);
        camera->syncFromOrbit();
        update();
    }
    void keyPressEvent(QKeyEvent* e) override {
        if (orbitControls) {
            if (e->key() == Qt::Key_W || e->key() == Qt::Key_Up) camera->distance = std::max(1.2f, camera->distance - 0.4f);
            else if (e->key() == Qt::Key_S || e->key() == Qt::Key_Down) camera->distance = std::min(80.0f, camera->distance + 0.4f);
            else if (e->key() == Qt::Key_A || e->key() == Qt::Key_Left) camera->yaw -= 5.0f;
            else if (e->key() == Qt::Key_D || e->key() == Qt::Key_Right) camera->yaw += 5.0f;
            camera->syncFromOrbit();
            update();
        }
        if (onKey) {
            HxVal ks = makeStr(e->text().isEmpty() ? QKeySequence(e->key()).toString().toStdString() : e->text().toStdString());
            onKey->call(&ks, 1);
            g_host->release(&ks);
        }
    }

private:
    QOpenGLShaderProgram* program_ = nullptr;
    QTimer* timer_ = nullptr;
    QPoint lastPos_;
    bool dragging_ = false;
};

// ============================================================================
// Handle Wrappers: Object3D, Camera3D, Light3D, ParticleSystem3D, Scene3D
// ============================================================================

struct ObjBox { std::shared_ptr<Object3D> ptr; };
struct CamBox { std::shared_ptr<Camera3D> ptr; };
struct LightBox { std::shared_ptr<Light3D> ptr; };
struct PartBox { std::shared_ptr<ParticleSystem3D> ptr; };
struct SceneBox { QPointer<Hx3DWidget> w; };

static std::vector<QPointer<Hx3DWidget>> g_scenes;

static int objMethod(HxRuntimeAPI* rt, void* p, const char*, const char* meth, const HxVal* a, int64_t n, HxVal* out) {
    auto* box = static_cast<ObjBox*>(p);
    if (!box || !box->ptr) { g_host->assign_out(out, hx_nul()); return 1; }
    auto& o = *box->ptr;
    std::string m(meth ? meth : "");
    if (m == "definir_position") {
        o.position = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 0)),
                               static_cast<float>(argNum(a, n, 1, "y", 0)),
                               static_cast<float>(argNum(a, n, 2, "z", 0)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "obtenir_position") {
        HxVal v[3] = { hx_float(o.position.x()), hx_float(o.position.y()), hx_float(o.position.z()) };
        HxVal l = hx_nul(); g_host->make_list(v, 3, &l); g_host->assign_out(out, l); return 1;
    }
    if (m == "definir_rotation") {
        o.rotation = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 0)),
                               static_cast<float>(argNum(a, n, 1, "y", 0)),
                               static_cast<float>(argNum(a, n, 2, "z", 0)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_echelle") {
        float sx = static_cast<float>(argNum(a, n, 0, "x", 1));
        float sy = static_cast<float>(argNum(a, n, 1, "y", sx));
        float sz = static_cast<float>(argNum(a, n, 2, "z", sx));
        o.scale = QVector3D(sx, sy, sz);
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "animer_rotation") {
        o.rotSpeed = QVector3D(static_cast<float>(argNum(a, n, 0, "vx", 0)),
                               static_cast<float>(argNum(a, n, 1, "vy", 30)),
                               static_cast<float>(argNum(a, n, 2, "vz", 0)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_couleur") {
        o.color = QColor(QString::fromStdString(argStr(a, n, 0, "couleur", "#579BFF")));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_texture") {
        QString tp = QString::fromStdString(argStr(a, n, 0, "chemin"));
        QImage im(tp);
        if (im.isNull()) { g_host->raise_error(rt, "ErreurFichier", ("Texture introuvable : " + tp.toStdString()).c_str()); return 1; }
        o.textureImg = im.convertToFormat(QImage::Format_ARGB32);
        g_host->assign_out(out, hx_bool(true)); return 1;
    }
    if (m == "definir_materiau") {
        o.shininess = static_cast<float>(argNum(a, n, 0, "brillance", 32.0));
        o.metallic = static_cast<float>(argNum(a, n, 1, "metallique", 0.1));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_visible") { o.visible = argBool(a, n, 0, "visible", true); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "nombre_triangles") { g_host->assign_out(out, hx_int(static_cast<int64_t>(o.mesh.indices.size() / 3))); return 1; }
    return 0;
}

static HxVal wrapObj(std::shared_ptr<Object3D> o) {
    HxVal out = hx_nul();
    g_host->make_handle("Objet3D", new ObjBox{std::move(o)},
                        [](void* p){ delete static_cast<ObjBox*>(p); }, objMethod, nullptr, nullptr, &out);
    return out;
}

static int camMethod(HxRuntimeAPI*, void* p, const char*, const char* meth, const HxVal* a, int64_t n, HxVal* out) {
    auto* box = static_cast<CamBox*>(p);
    if (!box || !box->ptr) { g_host->assign_out(out, hx_nul()); return 1; }
    auto& c = *box->ptr;
    std::string m(meth ? meth : "");
    if (m == "definir_position") {
        c.position = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 0)),
                               static_cast<float>(argNum(a, n, 1, "y", 2)),
                               static_cast<float>(argNum(a, n, 2, "z", 6)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "regarder") {
        c.target = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 0)),
                             static_cast<float>(argNum(a, n, 1, "y", 0)),
                             static_cast<float>(argNum(a, n, 2, "z", 0)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "orbiter") {
        c.yaw += static_cast<float>(argNum(a, n, 0, "yaw", 15));
        c.pitch += static_cast<float>(argNum(a, n, 1, "pitch", 0));
        c.syncFromOrbit();
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "zoomer") {
        c.distance = std::clamp(c.distance + static_cast<float>(argNum(a, n, 0, "delta", -1.0)), 1.0f, 100.0f);
        c.syncFromOrbit();
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_fov") { c.fov = static_cast<float>(argNum(a, n, 0, "fov", 45.0)); g_host->assign_out(out, hx_nul()); return 1; }
    return 0;
}

static int lightMethod(HxRuntimeAPI*, void* p, const char*, const char* meth, const HxVal* a, int64_t n, HxVal* out) {
    auto* box = static_cast<LightBox*>(p);
    if (!box || !box->ptr) { g_host->assign_out(out, hx_nul()); return 1; }
    auto& l = *box->ptr;
    std::string m(meth ? meth : "");
    if (m == "definir_position") {
        l.position = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 4)),
                               static_cast<float>(argNum(a, n, 1, "y", 8)),
                               static_cast<float>(argNum(a, n, 2, "z", 6)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_couleur") { l.color = QColor(QString::fromStdString(argStr(a, n, 0, "couleur", "#ffffff"))); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_intensite") { l.intensity = static_cast<float>(argNum(a, n, 0, "intensite", 1.0)); g_host->assign_out(out, hx_nul()); return 1; }
    return 0;
}

static int partMethod(HxRuntimeAPI*, void* p, const char*, const char* meth, const HxVal* a, int64_t n, HxVal* out) {
    auto* box = static_cast<PartBox*>(p);
    if (!box || !box->ptr) { g_host->assign_out(out, hx_nul()); return 1; }
    auto& ps = *box->ptr;
    std::string m(meth ? meth : "");
    if (m == "definir_position") {
        ps.origin = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 0)),
                              static_cast<float>(argNum(a, n, 1, "y", 0)),
                              static_cast<float>(argNum(a, n, 2, "z", 0)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "definir_couleur") { ps.color = QColor(QString::fromStdString(argStr(a, n, 0, "couleur", "#7dd3fc"))); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "nombre") { g_host->assign_out(out, hx_int(static_cast<int64_t>(ps.particles.size()))); return 1; }
    return 0;
}

static int sceneMethod(HxRuntimeAPI* rt, void* p, const char*, const char* meth, const HxVal* a, int64_t n, HxVal* out) {
    auto* sb = static_cast<SceneBox*>(p);
    if (!sb || !sb->w) { g_host->assign_out(out, hx_nul()); return 1; }
    Hx3DWidget* w = sb->w.data();
    std::string m(meth ? meth : "");

    if (m == "creer_camera") {
        auto c = std::make_shared<Camera3D>();
        c->position = argVec3(a, n, 0, "position", {0.0f, 2.2f, 6.0f});
        c->target = argVec3(a, n, 1, "cible", {0.0f, 0.0f, 0.0f});
        c->fov = static_cast<float>(argNum(a, n, 2, "fov", 45.0));
        HxVal h = hx_nul();
        g_host->make_handle("Camera3D", new CamBox{c}, [](void* x){ delete static_cast<CamBox*>(x); }, camMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h); return 1;
    }
    if (m == "creer_lumiere") {
        auto l = std::make_shared<Light3D>();
        l->type = argStr(a, n, 0, "type", "directionnelle");
        l->position = argVec3(a, n, 1, "position", {4.0f, 8.0f, 6.0f});
        l->color = QColor(QString::fromStdString(argStr(a, n, 2, "couleur", "#ffffff")));
        l->intensity = static_cast<float>(argNum(a, n, 3, "intensite", 1.0));
        HxVal h = hx_nul();
        g_host->make_handle("Lumiere3D", new LightBox{l}, [](void* x){ delete static_cast<LightBox*>(x); }, lightMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h); return 1;
    }
    if (m == "creer_cube") {
        auto o = std::make_shared<Object3D>();
        o->nom = "cube";
        o->mesh = buildCubeMesh(static_cast<float>(argNum(a, n, 0, "taille", 1.5)));
        o->color = QColor(QString::fromStdString(argStr(a, n, 1, "couleur", "#579BFF")));
        g_host->assign_out(out, wrapObj(o)); return 1;
    }
    if (m == "creer_sphere") {
        auto o = std::make_shared<Object3D>();
        o->nom = "sphere";
        o->mesh = buildSphereMesh(static_cast<float>(argNum(a, n, 0, "rayon", 1.0)), static_cast<int>(argInt(a, n, 1, "segments", 20)));
        o->color = QColor(QString::fromStdString(argStr(a, n, 2, "couleur", "#22c55e")));
        g_host->assign_out(out, wrapObj(o)); return 1;
    }
    if (m == "creer_plan") {
        auto o = std::make_shared<Object3D>();
        o->nom = "plan";
        o->mesh = buildPlaneMesh(static_cast<float>(argNum(a, n, 0, "largeur", 8.0)), static_cast<float>(argNum(a, n, 1, "profondeur", 8.0)));
        o->color = QColor(QString::fromStdString(argStr(a, n, 2, "couleur", "#26314c")));
        g_host->assign_out(out, wrapObj(o)); return 1;
    }
    if (m == "creer_cylindre") {
        auto o = std::make_shared<Object3D>();
        o->nom = "cylindre";
        o->mesh = buildCylinderMesh(static_cast<float>(argNum(a, n, 0, "rayon", 0.6)),
                                    static_cast<float>(argNum(a, n, 1, "hauteur", 1.6)),
                                    static_cast<int>(argInt(a, n, 2, "segments", 20)));
        o->color = QColor(QString::fromStdString(argStr(a, n, 3, "couleur", "#f59e0b")));
        g_host->assign_out(out, wrapObj(o)); return 1;
    }
    if (m == "charger_modele") {
        QString path = QString::fromStdString(argStr(a, n, 0, "chemin"));
        auto o = std::make_shared<Object3D>();
        o->nom = QFileInfo(path).baseName().toStdString();
        std::string err;
        bool ok = false;
        QString ext = QFileInfo(path).suffix().toLower();
        if (ext == "obj") ok = loadObjMesh(path, o->mesh, err);
        else if (ext == "gltf" || ext == "glb") ok = loadGltfOrGlbMesh(path, o->mesh, err);
        else err = "Format 3D non pris en charge (utilisez .obj, .gltf ou .glb) : " + path.toStdString();
        if (!ok) { g_host->raise_error(rt, "ErreurFichier", err.c_str()); return 1; }
        g_host->assign_out(out, wrapObj(o)); return 1;
    }
    if (m == "creer_particules") {
        auto ps = std::make_shared<ParticleSystem3D>();
        ps->color = QColor(QString::fromStdString(argStr(a, n, 1, "couleur", "#7dd3fc")));
        ps->speed = static_cast<float>(argNum(a, n, 2, "vitesse", 1.0));
        ps->init(static_cast<int>(argInt(a, n, 0, "nombre", 60)));
        HxVal h = hx_nul();
        g_host->make_handle("Particules3D", new PartBox{ps}, [](void* x){ delete static_cast<PartBox*>(x); }, partMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h); return 1;
    }
    if (m == "ajouter") {
        if (n >= 1 && a[0].kind == HX_HANDLE) {
            if (auto* ob = static_cast<ObjBox*>(g_host->get_handle_ptr(&a[0], "Objet3D"))) w->objects.push_back(ob->ptr);
            else if (auto* cb = static_cast<CamBox*>(g_host->get_handle_ptr(&a[0], "Camera3D"))) w->camera = cb->ptr;
            else if (auto* lb = static_cast<LightBox*>(g_host->get_handle_ptr(&a[0], "Lumiere3D"))) w->lights.insert(w->lights.begin(), lb->ptr);
            else if (auto* pb = static_cast<PartBox*>(g_host->get_handle_ptr(&a[0], "Particules3D"))) w->particles.push_back(pb->ptr);
        }
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "activer_controles_orbite") { w->orbitControls = argBool(a, n, 0, "actif", true); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "quand_mise_a_jour") {
        HxVal fn = hx_nul();
        if (g_host->arg_get(a, n, 0, "fonction", &fn) && fn.kind == HX_FONCTION) w->onUpdate = std::make_shared<HxCb3D>(rt, fn);
        g_host->release(&fn); g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "quand_touche") {
        HxVal fn = hx_nul();
        if (g_host->arg_get(a, n, 0, "fonction", &fn) && fn.kind == HX_FONCTION) w->onKey = std::make_shared<HxCb3D>(rt, fn);
        g_host->release(&fn); g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "avancer") {
        w->stepSimulation(static_cast<float>(argNum(a, n, 0, "dt", 0.016)));
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "capturer_image") {
        QString dest = QString::fromStdString(argStr(a, n, 0, "chemin"));
        QImage img = w->captureFrame();
        bool ok = !dest.isEmpty() && img.save(dest, "PNG");
        g_host->assign_out(out, hx_bool(ok)); return 1;
    }
    if (m == "statistiques") {
        int64_t tris = 0, pts = 0;
        for (const auto& o : w->objects) if (o) tris += static_cast<int64_t>(o->mesh.indices.size() / 3);
        for (const auto& ps : w->particles) if (ps) pts += static_cast<int64_t>(ps->particles.size());
        HxVal d = hx_nul(); g_host->make_dict(nullptr, 0, &d);
        HxVal v1 = hx_int(static_cast<int64_t>(w->objects.size())), v2 = hx_int(tris),
              v3 = hx_int(static_cast<int64_t>(w->lights.size())), v4 = hx_int(pts),
              v5 = hx_int(w->framesRendered), v6 = hx_bool(w->glReady);
        g_host->dict_set_str(&d, "objets", &v1);
        g_host->dict_set_str(&d, "triangles", &v2);
        g_host->dict_set_str(&d, "lumieres", &v3);
        g_host->dict_set_str(&d, "particules", &v4);
        g_host->dict_set_str(&d, "images_rendues", &v5);
        g_host->dict_set_str(&d, "opengl_actif", &v6);
        g_host->assign_out(out, d); return 1;
    }
    if (m == "differe") {
        int ms = static_cast<int>(argInt(a, n, 0, "ms", 20));
        HxVal fn = hx_nul();
        if (g_host->arg_get(a, n, 1, "fonction", &fn) && fn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCb3D>(rt, fn);
            QTimer::singleShot(ms, w, [cb]() { cb->call(nullptr, 0); });
        }
        g_host->release(&fn); g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "afficher") { w->show(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "fermer") { w->close(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "lancer") {
        auto* app = ensureApp();
        w->show();
        int code = app->exec();
        g_host->assign_out(out, hx_int(code)); return 1;
    }
    return 0;
}

static void buildModGraphique3D(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("graphique3d", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("version_moteur", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        g_host->assign_out(out, makeStr("HEXAL 3D Engine 3.0.0 (OpenGL / Qt 6 + OBJ/glTF/GLB)"));
    });
    reg("vecteur3", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        HxVal v[3] = { hx_float(argNum(a, n, 0, "x", 0)), hx_float(argNum(a, n, 1, "y", 0)), hx_float(argNum(a, n, 2, "z", 0)) };
        HxVal l = hx_nul(); g_host->make_list(v, 3, &l); g_host->assign_out(out, l);
    });
    reg("creer_scene", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureApp();
        auto* w = new Hx3DWidget();
        w->setWindowTitle(QString::fromStdString(argStr(a, n, 0, "titre", "HEXAL 3D")));
        w->resize(static_cast<int>(argInt(a, n, 1, "largeur", 960)),
                  static_cast<int>(argInt(a, n, 2, "hauteur", 600)));
        w->bgColor = QColor(QString::fromStdString(argStr(a, n, 3, "fond", "#0d1220")));
        g_scenes.push_back(w);
        HxVal h = hx_nul();
        g_host->make_handle("Scene3D", new SceneBox{w}, [](void* x){
            auto* sb = static_cast<SceneBox*>(x);
            if (sb && sb->w && QCoreApplication::instance()) delete sb->w.data();
            delete sb;
        }, sceneMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h);
    });
}

static void shutdown3D() {
    for (auto& s : g_scenes) {
        if (s) { s->close(); delete s.data(); }
    }
    g_scenes.clear();
    if (g_ownedApp) {
        delete g_ownedApp;
        g_ownedApp = nullptr;
    }
}

} // namespace hx3d

#ifdef _WIN32
#define HX3D_EXPORT __declspec(dllexport)
#else
#define HX3D_EXPORT __attribute__((visibility("default")))
#endif

extern "C" HX3D_EXPORT int hx_extension_get_module(
    const HxHostAPI* host, HxRuntimeAPI* rt, const char* mod_name, HxVal* out_mod) {
    if (!host || host->abi_version != HX_EXT_ABI_VERSION || !mod_name || !out_mod) return 0;
    hx3d::g_host = host;
    if (std::string(mod_name) == "graphique3d") {
        hx3d::buildModGraphique3D(rt, out_mod);
        return 1;
    }
    return 0;
}

extern "C" HX3D_EXPORT void hx_extension_shutdown() {
    hx3d::shutdown3D();
}
