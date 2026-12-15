// ============================================================================
// HEXAL 3.0.2 — Modular Optional 3D Graphics Engine (`hexal_3d.dll`)
// Real GPU OpenGL 3.3 Core (VAO/VBO/EBO + GPU Textures + Blinn-Phong + Grid/Axes)
// + Automatic Software Rasterizer Fallback (zero black-screen guarantee!)
// + Native Qt 6 Embedded Viewport (`scene.widget()` / `interface.viewport_3d()`)
// + OBJ & glTF/GLB Model Loaders
// ============================================================================

#include "runtime/hx_gui_abi.h"
#include "common/hx_version.hpp"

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
#include <QOpenGLBuffer>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPainter>
#include <QPointer>
#include <QSizePolicy>
#include <QSurfaceFormat>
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
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace hx3d {

static const HxHostAPI* g_host = nullptr;
static QApplication* g_ownedApp = nullptr;
static int g_argc = 1;
static char g_arg0[] = "hexal3d";
static char* g_argv[] = { g_arg0, nullptr };

static QSurfaceFormat makeDefault3DFormat() {
    QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
    fmt.setDepthBufferSize(24);
    fmt.setStencilBufferSize(8);
    fmt.setSamples(4);
#ifdef __APPLE__
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
#endif
    return fmt;
}

static QApplication* ensureApp() {
    if (auto* ex = qobject_cast<QApplication*>(QCoreApplication::instance())) return ex;
    if (!g_ownedApp) {
        if (const char* pp = std::getenv("QT_PLUGIN_PATH"); pp && *pp) {
            QCoreApplication::setLibraryPaths(QStringList{QString::fromUtf8(pp)});
        }
        QSurfaceFormat::setDefaultFormat(makeDefault3DFormat());
        g_ownedApp = new QApplication(g_argc, g_argv);
        g_ownedApp->setApplicationName("HEXAL 3D");
        g_ownedApp->setApplicationVersion(HEXAL_VERSION_STR);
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

struct HxCb3D;
static std::mutex g_cb3dMtx;
static std::unordered_set<HxCb3D*> g_liveCb3D;

struct HxCb3D {
    HxRuntimeAPI* rt = nullptr;
    HxVal fn = hx_nul();
    HxCb3D(HxRuntimeAPI* r, HxVal f) : rt(r), fn(f) {
        if (g_host) g_host->retain(&fn);
        std::lock_guard<std::mutex> lk(g_cb3dMtx);
        g_liveCb3D.insert(this);
    }
    ~HxCb3D() {
        {
            std::lock_guard<std::mutex> lk(g_cb3dMtx);
            g_liveCb3D.erase(this);
        }
        releaseNow();
    }
    void releaseNow() {
        if (g_host && fn.kind != HX_NUL) g_host->release(&fn);
        fn = hx_nul();
    }
    void call(const HxVal* args, int64_t argc) {
        if (!g_host || !rt || fn.kind != HX_FONCTION) return;
        HxVal out = hx_nul();
        g_host->call_callback(rt, &fn, args, argc, &out);
        g_host->release(&out);
    }
};

static void releaseAllCb3D() {
    std::vector<HxCb3D*> cbs;
    {
        std::lock_guard<std::mutex> lk(g_cb3dMtx);
        cbs.assign(g_liveCb3D.begin(), g_liveCb3D.end());
    }
    for (HxCb3D* cb : cbs) if (cb) cb->releaseNow();
}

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
    uint64_t textureGen = 0;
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
    void syncOrbitFromPosition() {
        QVector3D d = position - target;
        float len = d.length();
        if (len < 0.001f) return;
        distance = std::clamp(len, 0.5f, 200.0f);
        pitch = std::clamp(std::asin(std::clamp(d.y() / len, -1.0f, 1.0f)) * 180.0f / 3.14159265f, -85.0f, 85.0f);
        yaw = std::atan2(d.x(), d.z()) * 180.0f / 3.14159265f;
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

static QImage makeCheckerboardTexture(int sz = 128, const QColor& c1 = QColor("#38bdf8"), const QColor& c2 = QColor("#1e3a8a")) {
    QImage img(sz, sz, QImage::Format_ARGB32);
    int tile = std::max(8, sz / 8);
    for (int y = 0; y < sz; ++y) {
        for (int x = 0; x < sz; ++x) {
            bool odd = (((x / tile) + (y / tile)) & 1) != 0;
            img.setPixelColor(x, y, odd ? c1 : c2);
        }
    }
    return img;
}

struct LineVertex3D {
    QVector3D pos;
    QVector3D color;
};

static void buildGridAndAxesLines(bool showGrid, bool showAxes, std::vector<LineVertex3D>& out) {
    out.clear();
    if (showGrid) {
        QVector3D majorCol(0.32f, 0.40f, 0.54f);
        QVector3D minorCol(0.20f, 0.26f, 0.38f);
        for (int i = -6; i <= 6; ++i) {
            QVector3D col = (i == 0) ? majorCol : minorCol;
            float fi = static_cast<float>(i);
            out.push_back({QVector3D(fi, 0.002f, -6.0f), col});
            out.push_back({QVector3D(fi, 0.002f,  6.0f), col});
            out.push_back({QVector3D(-6.0f, 0.002f, fi), col});
            out.push_back({QVector3D( 6.0f, 0.002f, fi), col});
        }
    }
    if (showAxes) {
        // +X Rouge, +Y Vert, +Z Bleu
        out.push_back({QVector3D(0.0f, 0.01f, 0.0f), QVector3D(0.96f, 0.28f, 0.28f)});
        out.push_back({QVector3D(2.5f, 0.01f, 0.0f), QVector3D(0.96f, 0.28f, 0.28f)});
        out.push_back({QVector3D(0.0f, 0.01f, 0.0f), QVector3D(0.22f, 0.88f, 0.42f)});
        out.push_back({QVector3D(0.0f, 2.51f, 0.0f), QVector3D(0.22f, 0.88f, 0.42f)});
        out.push_back({QVector3D(0.0f, 0.01f, 0.0f), QVector3D(0.28f, 0.58f, 0.98f)});
        out.push_back({QVector3D(0.0f, 0.01f, 2.5f), QVector3D(0.28f, 0.58f, 0.98f)});
    }
}

static QImage renderSoftwareFrame(int W, int H, const QColor& bg, const Camera3D& cam,
                                  const std::vector<std::shared_ptr<Object3D>>& objects,
                                  const std::vector<std::shared_ptr<Light3D>>& lights,
                                  const std::vector<std::shared_ptr<ParticleSystem3D>>& particles,
                                  bool showGrid = true, bool showAxes = true) {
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

    auto drawLine3D = [&](const QVector3D& p0, const QVector3D& p1, const QVector3D& rgb) {
        QVector4D c0 = vp * QVector4D(p0, 1.0f);
        QVector4D c1 = vp * QVector4D(p1, 1.0f);
        if (c0.w() <= 0.05f || c1.w() <= 0.05f) return;
        QVector3D s0((c0.x() / c0.w() * 0.5f + 0.5f) * W, (0.5f - c0.y() / c0.w() * 0.5f) * H, c0.z() / c0.w());
        QVector3D s1((c1.x() / c1.w() * 0.5f + 0.5f) * W, (0.5f - c1.y() / c1.w() * 0.5f) * H, c1.z() / c1.w());
        int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::fabs(s1.x() - s0.x()), std::fabs(s1.y() - s0.y())))));
        steps = std::min(steps, std::max(W, H) * 2);
        QRgb col = qRgb(std::clamp(int(rgb.x() * 255.0f), 0, 255),
                        std::clamp(int(rgb.y() * 255.0f), 0, 255),
                        std::clamp(int(rgb.z() * 255.0f), 0, 255));
        for (int i = 0; i <= steps; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(steps);
            int x = static_cast<int>(s0.x() + (s1.x() - s0.x()) * t);
            int y = static_cast<int>(s0.y() + (s1.y() - s0.y()) * t);
            float z = s0.z() + (s1.z() - s0.z()) * t - 0.0005f;
            if (z >= -1.0f && z <= 1.0f) setPixel(x, y, z, col);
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

            // Compute Blinn-Phong diffuse + specular shading for triangle
            auto mulN = [&](const QVector3D& n) {
                return QVector3D(
                    normMat(0, 0) * n.x() + normMat(0, 1) * n.y() + normMat(0, 2) * n.z(),
                    normMat(1, 0) * n.x() + normMat(1, 1) * n.y() + normMat(1, 2) * n.z(),
                    normMat(2, 0) * n.x() + normMat(2, 1) * n.y() + normMat(2, 2) * n.z()).normalized();
            };
            QVector3D wn = (mulN(v0.normal) + mulN(v1.normal) + mulN(v2.normal)).normalized();
            QVector3D wPos = (model * QVector4D((v0.pos + v1.pos + v2.pos) / 3.0f, 1.0f)).toVector3D();
            QVector3D viewDir = (cam.position - wPos).normalized();
            QVector3D halfDir = (lightDir + viewDir).normalized();
            float diff = std::max(0.0f, QVector3D::dotProduct(wn, lightDir)) * lightInt;
            float spec = std::pow(std::max(0.0f, QVector3D::dotProduct(wn, halfDir)), std::max(4.0f, obj->shininess)) * (0.20f + 0.35f * obj->metallic) * lightInt;
            float shade = std::clamp(0.28f + 0.72f * diff, 0.0f, 1.0f);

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
                    int r = std::clamp(static_cast<int>((base.red() * shade + spec * 255.0f) * (lightCol.red() / 255.0f)), 0, 255);
                    int g = std::clamp(static_cast<int>((base.green() * shade + spec * 255.0f) * (lightCol.green() / 255.0f)), 0, 255);
                    int b = std::clamp(static_cast<int>((base.blue() * shade + spec * 255.0f) * (lightCol.blue() / 255.0f)), 0, 255);
                    setPixel(x, y, z, qRgb(r, g, b));
                }
            }
        }
    }

    // Draw reference ground grid & XYZ axes (depth-tested)
    std::vector<LineVertex3D> lines;
    buildGridAndAxesLines(showGrid, showAxes, lines);
    for (size_t i = 0; i + 1 < lines.size(); i += 2) {
        drawLine3D(lines[i].pos, lines[i + 1].pos, lines[i].color);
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
// GPU OpenGL 3.3 Core Interactive QOpenGLWidget (VAO/VBO/EBO + Software Fallback)
// ============================================================================

struct GpuMeshEntry {
    QOpenGLVertexArrayObject vao;
    QOpenGLBuffer vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer ebo{QOpenGLBuffer::IndexBuffer};
    std::unique_ptr<QOpenGLTexture> texture;
    uint64_t uploadedTexGen = 0;
    size_t vertexCount = 0;
    size_t indexCount = 0;
    bool ready = false;
};

class Hx3DWidget : public QOpenGLWidget, protected QOpenGLFunctions {
public:
    QColor bgColor{"#16213e"};
    std::shared_ptr<Camera3D> camera = std::make_shared<Camera3D>();
    std::vector<std::shared_ptr<Object3D>> objects;
    std::vector<std::shared_ptr<Light3D>> lights;
    std::vector<std::shared_ptr<ParticleSystem3D>> particles;
    std::shared_ptr<HxCb3D> onUpdate;
    std::shared_ptr<HxCb3D> onKey;
    bool orbitControls = true;
    bool showGrid = true;
    bool showAxes = true;
    bool glReady = false;
    std::string glVersionStr = "non_initialise";
    std::string glErrorStr;
    std::string lastRenderBackend = "logiciel_cpu";
    int64_t framesRendered = 0;

    explicit Hx3DWidget(QWidget* parent = nullptr) : QOpenGLWidget(parent) {
        setFormat(makeDefault3DFormat());
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(240, 180);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        lights.push_back(std::make_shared<Light3D>());
        timer_ = new QTimer(this);
        connect(timer_, &QTimer::timeout, this, [this]() {
            stepSimulation(0.016f);
            update();
        });
        timer_->start(16);
    }

    ~Hx3DWidget() override {
        cleanupGLResources();
    }

    void cleanupGLResources() {
        if (context() && context()->isValid()) {
            makeCurrent();
            gpuMeshes_.clear();
            lineVbo_.destroy();
            lineVao_.destroy();
            partVbo_.destroy();
            partVao_.destroy();
            delete lineProgram_; lineProgram_ = nullptr;
            delete program_; program_ = nullptr;
            doneCurrent();
        } else {
            gpuMeshes_.clear();
            delete lineProgram_; lineProgram_ = nullptr;
            delete program_; program_ = nullptr;
        }
        glReady = false;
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
            if (!fb.isNull()) {
                lastRenderBackend = "opengl_gpu";
                return fb;
            }
        }
        lastRenderBackend = "logiciel_cpu";
        return renderSoftwareFrame(std::max(width(), 640), std::max(height(), 400),
                                   bgColor, *camera, objects, lights, particles, showGrid, showAxes);
    }

protected:
    bool compileMeshShader(const char* vs, const char* fs) {
        if (program_) { delete program_; program_ = nullptr; }
        program_ = new QOpenGLShaderProgram(this);
        if (program_->addShaderFromSourceCode(QOpenGLShader::Vertex, vs) &&
            program_->addShaderFromSourceCode(QOpenGLShader::Fragment, fs) &&
            program_->link()) {
            return true;
        }
        glErrorStr = program_->log().toStdString();
        delete program_; program_ = nullptr;
        return false;
    }

    bool compileLineShader(const char* vs, const char* fs) {
        if (lineProgram_) { delete lineProgram_; lineProgram_ = nullptr; }
        lineProgram_ = new QOpenGLShaderProgram(this);
        if (lineProgram_->addShaderFromSourceCode(QOpenGLShader::Vertex, vs) &&
            lineProgram_->addShaderFromSourceCode(QOpenGLShader::Fragment, fs) &&
            lineProgram_->link()) {
            return true;
        }
        delete lineProgram_; lineProgram_ = nullptr;
        return false;
    }

    void initializeGL() override {
        glReady = false;
        glErrorStr.clear();
        if (!context() || !context()->isValid()) {
            glErrorStr = "Contexte OpenGL indisponible (repli logiciel actif).";
            return;
        }
        initializeOpenGLFunctions();
        if (const GLubyte* vstr = glGetString(GL_VERSION)) {
            glVersionStr = reinterpret_cast<const char*>(vstr);
        }
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);

        // 1. Modern OpenGL 3.3 Core shaders (Windows/Linux/macOS Core Profile)
        static const char* vs330 =
            "#version 330 core\n"
            "layout(location = 0) in vec3 aPos;\n"
            "layout(location = 1) in vec3 aNorm;\n"
            "layout(location = 2) in vec2 aUv;\n"
            "uniform mat4 uMVP;\n"
            "uniform mat4 uModel;\n"
            "out vec3 vNorm;\n"
            "out vec3 vWorldPos;\n"
            "out vec2 vUv;\n"
            "void main() {\n"
            "  vec4 wp = uModel * vec4(aPos, 1.0);\n"
            "  vWorldPos = wp.xyz;\n"
            "  vNorm = normalize(mat3(uModel) * aNorm);\n"
            "  vUv = aUv;\n"
            "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
            "}\n";
        static const char* fs330 =
            "#version 330 core\n"
            "in vec3 vNorm;\n"
            "in vec3 vWorldPos;\n"
            "in vec2 vUv;\n"
            "uniform vec3 uColor;\n"
            "uniform vec3 uLightDir;\n"
            "uniform vec3 uLightCol;\n"
            "uniform float uLightInt;\n"
            "uniform vec3 uViewPos;\n"
            "uniform float uShininess;\n"
            "uniform float uMetallic;\n"
            "uniform int uUseTex;\n"
            "uniform sampler2D uTex;\n"
            "out vec4 FragColor;\n"
            "void main() {\n"
            "  vec3 base = (uUseTex != 0) ? texture(uTex, vUv).rgb : uColor;\n"
            "  vec3 N = normalize(vNorm);\n"
            "  vec3 L = normalize(uLightDir);\n"
            "  vec3 V = normalize(uViewPos - vWorldPos);\n"
            "  vec3 H = normalize(L + V);\n"
            "  float diff = max(dot(N, L), 0.0) * uLightInt;\n"
            "  float spec = pow(max(dot(N, H), 0.0), max(4.0, uShininess)) * (0.20 + 0.35 * uMetallic) * uLightInt;\n"
            "  vec3 col = base * uLightCol * (0.28 + 0.72 * diff) + uLightCol * spec;\n"
            "  FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
            "}\n";

        // 2. OpenGL ES 3.0 fallback (ANGLE / embedded / Wayland GLES)
        static const char* vs300es =
            "#version 300 es\n"
            "precision mediump float;\n"
            "layout(location = 0) in vec3 aPos;\n"
            "layout(location = 1) in vec3 aNorm;\n"
            "layout(location = 2) in vec2 aUv;\n"
            "uniform mat4 uMVP;\n"
            "uniform mat4 uModel;\n"
            "out vec3 vNorm;\n"
            "out vec3 vWorldPos;\n"
            "out vec2 vUv;\n"
            "void main() {\n"
            "  vec4 wp = uModel * vec4(aPos, 1.0);\n"
            "  vWorldPos = wp.xyz;\n"
            "  vNorm = normalize(mat3(uModel) * aNorm);\n"
            "  vUv = aUv;\n"
            "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
            "}\n";
        static const char* fs300es =
            "#version 300 es\n"
            "precision mediump float;\n"
            "in vec3 vNorm;\n"
            "in vec3 vWorldPos;\n"
            "in vec2 vUv;\n"
            "uniform vec3 uColor;\n"
            "uniform vec3 uLightDir;\n"
            "uniform vec3 uLightCol;\n"
            "uniform float uLightInt;\n"
            "uniform vec3 uViewPos;\n"
            "uniform float uShininess;\n"
            "uniform float uMetallic;\n"
            "uniform int uUseTex;\n"
            "uniform sampler2D uTex;\n"
            "out vec4 FragColor;\n"
            "void main() {\n"
            "  vec3 base = (uUseTex != 0) ? texture(uTex, vUv).rgb : uColor;\n"
            "  vec3 N = normalize(vNorm);\n"
            "  vec3 L = normalize(uLightDir);\n"
            "  vec3 V = normalize(uViewPos - vWorldPos);\n"
            "  vec3 H = normalize(L + V);\n"
            "  float diff = max(dot(N, L), 0.0) * uLightInt;\n"
            "  float spec = pow(max(dot(N, H), 0.0), max(4.0, uShininess)) * (0.20 + 0.35 * uMetallic) * uLightInt;\n"
            "  vec3 col = base * uLightCol * (0.28 + 0.72 * diff) + uLightCol * spec;\n"
            "  FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
            "}\n";

        // 3. Legacy OpenGL 2.1 / GLSL 1.20 fallback (Mesa llvmpipe / old drivers)
        static const char* vs120 =
            "attribute vec3 aPos;\n"
            "attribute vec3 aNorm;\n"
            "attribute vec2 aUv;\n"
            "uniform mat4 uMVP;\n"
            "uniform mat4 uModel;\n"
            "varying vec3 vNorm;\n"
            "varying vec2 vUv;\n"
            "void main() {\n"
            "  vNorm = normalize(mat3(uModel) * aNorm);\n"
            "  vUv = aUv;\n"
            "  gl_Position = uMVP * vec4(aPos, 1.0);\n"
            "}\n";
        static const char* fs120 =
            "varying vec3 vNorm;\n"
            "varying vec2 vUv;\n"
            "uniform vec3 uColor;\n"
            "uniform vec3 uLightDir;\n"
            "uniform vec3 uLightCol;\n"
            "uniform float uLightInt;\n"
            "uniform int uUseTex;\n"
            "uniform sampler2D uTex;\n"
            "void main() {\n"
            "  vec3 base = (uUseTex != 0) ? texture2D(uTex, vUv).rgb : uColor;\n"
            "  float diff = max(dot(normalize(vNorm), normalize(uLightDir)), 0.0) * uLightInt;\n"
            "  vec3 col = base * uLightCol * (0.28 + 0.72 * diff);\n"
            "  gl_FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
            "}\n";

        static const char* lvs330 =
            "#version 330 core\n"
            "layout(location = 0) in vec3 aPos;\n"
            "layout(location = 1) in vec3 aCol;\n"
            "uniform mat4 uVP;\n"
            "out vec3 vCol;\n"
            "void main() { vCol = aCol; gl_Position = uVP * vec4(aPos, 1.0); }\n";
        static const char* lfs330 =
            "#version 330 core\n"
            "in vec3 vCol;\n"
            "out vec4 FragColor;\n"
            "void main() { FragColor = vec4(vCol, 1.0); }\n";

        static const char* lvs300es =
            "#version 300 es\n"
            "precision mediump float;\n"
            "layout(location = 0) in vec3 aPos;\n"
            "layout(location = 1) in vec3 aCol;\n"
            "uniform mat4 uVP;\n"
            "out vec3 vCol;\n"
            "void main() { vCol = aCol; gl_Position = uVP * vec4(aPos, 1.0); }\n";
        static const char* lfs300es =
            "#version 300 es\n"
            "precision mediump float;\n"
            "in vec3 vCol;\n"
            "out vec4 FragColor;\n"
            "void main() { FragColor = vec4(vCol, 1.0); }\n";

        static const char* lvs120 =
            "attribute vec3 aPos;\n"
            "attribute vec3 aCol;\n"
            "uniform mat4 uVP;\n"
            "varying vec3 vCol;\n"
            "void main() { vCol = aCol; gl_Position = uVP * vec4(aPos, 1.0); }\n";
        static const char* lfs120 =
            "varying vec3 vCol;\n"
            "void main() { gl_FragColor = vec4(vCol, 1.0); }\n";

        bool ok = false;
        if (compileMeshShader(vs330, fs330)) {
            ok = true;
            compileLineShader(lvs330, lfs330);
        } else if (compileMeshShader(vs300es, fs300es)) {
            ok = true;
            compileLineShader(lvs300es, lfs300es);
        } else if (compileMeshShader(vs120, fs120)) {
            ok = true;
            compileLineShader(lvs120, lfs120);
        }

        if (ok) {
            lineVao_.create();
            lineVbo_.create();
            partVao_.create();
            partVbo_.create();
            glReady = true;
            glErrorStr.clear();
        }
    }

    void resizeGL(int w, int h) override {
        if (glReady) {
            qreal dpr = devicePixelRatioF();
            glViewport(0, 0, std::max(1, static_cast<int>(w * dpr)), std::max(1, static_cast<int>(h * dpr)));
        }
    }

    GpuMeshEntry& ensureGpuMesh(const std::shared_ptr<Object3D>& obj) {
        auto& entry = gpuMeshes_[obj.get()];
        if (!entry.ready || entry.vertexCount != obj->mesh.vertices.size() || entry.indexCount != obj->mesh.indices.size()) {
            if (!entry.vao.isCreated()) entry.vao.create();
            if (!entry.vbo.isCreated()) entry.vbo.create();
            if (!entry.ebo.isCreated()) entry.ebo.create();

            entry.vao.bind();
            entry.vbo.bind();
            entry.vbo.setUsagePattern(QOpenGLBuffer::StaticDraw);
            entry.vbo.allocate(obj->mesh.vertices.data(),
                               static_cast<int>(obj->mesh.vertices.size() * sizeof(Vertex3D)));
            entry.ebo.bind();
            entry.ebo.setUsagePattern(QOpenGLBuffer::StaticDraw);
            entry.ebo.allocate(obj->mesh.indices.data(),
                               static_cast<int>(obj->mesh.indices.size() * sizeof(uint32_t)));

            int locPos = program_->attributeLocation("aPos");
            int locNorm = program_->attributeLocation("aNorm");
            int locUv = program_->attributeLocation("aUv");
            if (locPos >= 0) {
                program_->enableAttributeArray(locPos);
                program_->setAttributeBuffer(locPos, GL_FLOAT, offsetof(Vertex3D, pos), 3, sizeof(Vertex3D));
            }
            if (locNorm >= 0) {
                program_->enableAttributeArray(locNorm);
                program_->setAttributeBuffer(locNorm, GL_FLOAT, offsetof(Vertex3D, normal), 3, sizeof(Vertex3D));
            }
            if (locUv >= 0) {
                program_->enableAttributeArray(locUv);
                program_->setAttributeBuffer(locUv, GL_FLOAT, offsetof(Vertex3D, uv), 2, sizeof(Vertex3D));
            }
            entry.vao.release();
            entry.vbo.release();
            entry.ebo.release();
            entry.vertexCount = obj->mesh.vertices.size();
            entry.indexCount = obj->mesh.indices.size();
            entry.ready = true;
        }
        if (!obj->textureImg.isNull() && (!entry.texture || entry.uploadedTexGen != obj->textureGen)) {
            entry.texture = std::make_unique<QOpenGLTexture>(obj->textureImg.mirrored());
            entry.texture->setMinificationFilter(QOpenGLTexture::LinearMipMapLinear);
            entry.texture->setMagnificationFilter(QOpenGLTexture::Linear);
            entry.texture->setWrapMode(QOpenGLTexture::Repeat);
            entry.uploadedTexGen = obj->textureGen;
        }
        return entry;
    }

    void paintGL() override {
        // Automatic guaranteed software-frame fallback if OpenGL is unavailable or failed to initialize (ZERO black screen!)
        if (!glReady || !program_ || !context() || !context()->isValid()) {
            lastRenderBackend = "logiciel_cpu";
            QImage frame = renderSoftwareFrame(std::max(1, width()), std::max(1, height()),
                                               bgColor, *camera, objects, lights, particles, showGrid, showAxes);
            QPainter p(this);
            p.drawImage(rect(), frame);
            return;
        }

        lastRenderBackend = "opengl_gpu";
        qreal dpr = devicePixelRatioF();
        glViewport(0, 0, std::max(1, static_cast<int>(width() * dpr)), std::max(1, static_cast<int>(height() * dpr)));
        glEnable(GL_DEPTH_TEST);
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

        // 1. Render lit & textured 3D meshes via VAO + VBO + EBO
        program_->bind();
        program_->setUniformValue("uLightDir", ldir);
        program_->setUniformValue("uLightCol", lcol);
        program_->setUniformValue("uLightInt", lint);
        program_->setUniformValue("uViewPos", camera->position);
        program_->setUniformValue("uTex", 0);

        for (const auto& obj : objects) {
            if (!obj || !obj->visible || obj->mesh.indices.empty()) continue;
            GpuMeshEntry& gpu = ensureGpuMesh(obj);
            QMatrix4x4 model = obj->modelMatrix();
            program_->setUniformValue("uModel", model);
            program_->setUniformValue("uMVP", vp * model);
            program_->setUniformValue("uColor", QVector3D(obj->color.redF(), obj->color.greenF(), obj->color.blueF()));
            program_->setUniformValue("uShininess", obj->shininess);
            program_->setUniformValue("uMetallic", obj->metallic);
            if (gpu.texture && !obj->textureImg.isNull()) {
                program_->setUniformValue("uUseTex", 1);
                glActiveTexture(GL_TEXTURE0);
                gpu.texture->bind(0);
            } else {
                program_->setUniformValue("uUseTex", 0);
            }
            gpu.vao.bind();
            glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(gpu.indexCount), GL_UNSIGNED_INT, nullptr);
            gpu.vao.release();
            if (gpu.texture && !obj->textureImg.isNull()) {
                gpu.texture->release(0);
            }
        }
        program_->release();

        // 2. Render reference ground grid, XYZ axes & particle points via line shader VAO/VBO
        if (lineProgram_ && (showGrid || showAxes || !particles.empty())) {
            lineProgram_->bind();
            lineProgram_->setUniformValue("uVP", vp);
            int lPos = lineProgram_->attributeLocation("aPos");
            int lCol = lineProgram_->attributeLocation("aCol");

            if (showGrid || showAxes) {
                std::vector<LineVertex3D> lines;
                buildGridAndAxesLines(showGrid, showAxes, lines);
                if (!lines.empty()) {
                    lineVao_.bind();
                    lineVbo_.bind();
                    lineVbo_.allocate(lines.data(), static_cast<int>(lines.size() * sizeof(LineVertex3D)));
                    if (lPos >= 0) {
                        lineProgram_->enableAttributeArray(lPos);
                        lineProgram_->setAttributeBuffer(lPos, GL_FLOAT, offsetof(LineVertex3D, pos), 3, sizeof(LineVertex3D));
                    }
                    if (lCol >= 0) {
                        lineProgram_->enableAttributeArray(lCol);
                        lineProgram_->setAttributeBuffer(lCol, GL_FLOAT, offsetof(LineVertex3D, color), 3, sizeof(LineVertex3D));
                    }
                    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size()));
                    lineVbo_.release();
                    lineVao_.release();
                }
            }

            if (!particles.empty()) {
                std::vector<LineVertex3D> pts;
                for (const auto& ps : particles) {
                    if (!ps) continue;
                    QVector3D pc(ps->color.redF(), ps->color.greenF(), ps->color.blueF());
                    for (const auto& pt : ps->particles) {
                        pts.push_back({pt.pos, pc});
                    }
                }
                if (!pts.empty()) {
                    partVao_.bind();
                    partVbo_.bind();
                    partVbo_.allocate(pts.data(), static_cast<int>(pts.size() * sizeof(LineVertex3D)));
                    if (lPos >= 0) {
                        lineProgram_->enableAttributeArray(lPos);
                        lineProgram_->setAttributeBuffer(lPos, GL_FLOAT, offsetof(LineVertex3D, pos), 3, sizeof(LineVertex3D));
                    }
                    if (lCol >= 0) {
                        lineProgram_->enableAttributeArray(lCol);
                        lineProgram_->setAttributeBuffer(lCol, GL_FLOAT, offsetof(LineVertex3D, color), 3, sizeof(LineVertex3D));
                    }
                    glDrawArrays(GL_POINTS, 0, static_cast<GLsizei>(pts.size()));
                    partVbo_.release();
                    partVao_.release();
                }
            }
            lineProgram_->release();
        }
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
    QOpenGLShaderProgram* lineProgram_ = nullptr;
    QOpenGLVertexArrayObject lineVao_;
    QOpenGLBuffer lineVbo_{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject partVao_;
    QOpenGLBuffer partVbo_{QOpenGLBuffer::VertexBuffer};
    std::unordered_map<const Object3D*, GpuMeshEntry> gpuMeshes_;
    QTimer* timer_ = nullptr;
    QPoint lastPos_;
    bool dragging_ = false;
};

// ============================================================================
// Handle Wrappers: Object3D, Camera3D, Light3D, ParticleSystem3D, Scene3D, Viewport3D
// ============================================================================

struct ObjBox { std::shared_ptr<Object3D> ptr; };
struct CamBox { std::shared_ptr<Camera3D> ptr; };
struct LightBox { std::shared_ptr<Light3D> ptr; };
struct PartBox { std::shared_ptr<ParticleSystem3D> ptr; };
// Both SceneBox and Viewport3DBox begin with HxExternalWidgetHeader so hexal_qt6
// can embed the live QOpenGLWidget natively inside any Qt 6 layout!
struct SceneBox {
    HxExternalWidgetHeader hdr;
    QPointer<Hx3DWidget> w;
};
struct Viewport3DBox {
    HxExternalWidgetHeader hdr;
    QPointer<Hx3DWidget> w;
};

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
        ++o.textureGen;
        g_host->assign_out(out, hx_bool(true)); return 1;
    }
    if (m == "definir_texture_damier") {
        QColor c1(QString::fromStdString(argStr(a, n, 0, "couleur1", "#38bdf8")));
        QColor c2(QString::fromStdString(argStr(a, n, 1, "couleur2", "#1e3a8a")));
        int sz = static_cast<int>(argInt(a, n, 2, "taille", 128));
        o.textureImg = makeCheckerboardTexture(std::clamp(sz, 16, 1024), c1, c2);
        ++o.textureGen;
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
        c.syncOrbitFromPosition();
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "regarder") {
        c.target = QVector3D(static_cast<float>(argNum(a, n, 0, "x", 0)),
                             static_cast<float>(argNum(a, n, 1, "y", 0)),
                             static_cast<float>(argNum(a, n, 2, "z", 0)));
        c.syncOrbitFromPosition();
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
        c->syncOrbitFromPosition();
        HxVal h = hx_nul();
        g_host->make_handle("Camera3D", new CamBox{c}, [](void* x){ delete static_cast<CamBox*>(x); }, camMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h); return 1;
    }
    if (m == "obtenir_camera") {
        HxVal h = hx_nul();
        g_host->make_handle("Camera3D", new CamBox{w->camera}, [](void* x){ delete static_cast<CamBox*>(x); }, camMethod, nullptr, nullptr, &h);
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
    if (m == "afficher_grille") { w->showGrid = argBool(a, n, 0, "actif", true); w->update(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "afficher_axes") { w->showAxes = argBool(a, n, 0, "actif", true); w->update(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_fond") { w->bgColor = QColor(QString::fromStdString(argStr(a, n, 0, "couleur", "#16213e"))); w->update(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "redimensionner") {
        int rw = static_cast<int>(argInt(a, n, 0, "largeur", 800));
        int rh = static_cast<int>(argInt(a, n, 1, "hauteur", 600));
        w->resize(std::max(64, rw), std::max(64, rh));
        w->update();
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "actualiser") { w->update(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "vider") {
        w->objects.clear();
        w->particles.clear();
        w->update();
        g_host->assign_out(out, hx_nul()); return 1;
    }
    if (m == "supprimer") {
        bool removed = false;
        if (n >= 1 && a[0].kind == HX_HANDLE) {
            if (auto* ob = static_cast<ObjBox*>(g_host->get_handle_ptr(&a[0], "Objet3D"))) {
                auto it = std::remove(w->objects.begin(), w->objects.end(), ob->ptr);
                if (it != w->objects.end()) { w->objects.erase(it, w->objects.end()); removed = true; }
            } else if (auto* pb = static_cast<PartBox*>(g_host->get_handle_ptr(&a[0], "Particules3D"))) {
                auto it = std::remove(w->particles.begin(), w->particles.end(), pb->ptr);
                if (it != w->particles.end()) { w->particles.erase(it, w->particles.end()); removed = true; }
            }
        }
        w->update();
        g_host->assign_out(out, hx_bool(removed)); return 1;
    }
    if (m == "widget" || m == "viewport") {
        w->setMinimumSize(std::max(160, static_cast<int>(argInt(a, n, 0, "largeur_min", 320))),
                          std::max(120, static_cast<int>(argInt(a, n, 1, "hauteur_min", 220))));
        w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        auto* vb = new Viewport3DBox{{HX_EXT_WIDGET_MAGIC, static_cast<QWidget*>(w)}, w};
        HxVal h = hx_nul();
        g_host->make_handle("Viewport3D", vb,
            [](void* x){ delete static_cast<Viewport3DBox*>(x); },
            [](HxRuntimeAPI* r2, void* vp, const char*, const char* vm, const HxVal* va, int64_t vn, HxVal* vo) -> int {
                auto* box = static_cast<Viewport3DBox*>(vp);
                if (!box || !box->w) { g_host->assign_out(vo, hx_nul()); return 1; }
                Hx3DWidget* vw = box->w.data();
                std::string mm(vm ? vm : "");
                if (mm == "definir_taille_min") {
                    vw->setMinimumSize(static_cast<int>(argInt(va, vn, 0, "largeur", 320)),
                                       static_cast<int>(argInt(va, vn, 1, "hauteur", 220)));
                    g_host->assign_out(vo, hx_nul()); return 1;
                }
                if (mm == "definir_visible") { vw->setVisible(argBool(va, vn, 0, "visible", true)); g_host->assign_out(vo, hx_nul()); return 1; }
                if (mm == "actualiser") { vw->update(); g_host->assign_out(vo, hx_nul()); return 1; }
                if (mm == "capturer_image") {
                    QString dest = QString::fromStdString(argStr(va, vn, 0, "chemin"));
                    QImage img = vw->captureFrame();
                    g_host->assign_out(vo, hx_bool(!dest.isEmpty() && img.save(dest, "PNG"))); return 1;
                }
                if (mm == "largeur") { g_host->assign_out(vo, hx_int(vw->width())); return 1; }
                if (mm == "hauteur") { g_host->assign_out(vo, hx_int(vw->height())); return 1; }
                (void)r2;
                return 0;
            }, nullptr, nullptr, &h);
        g_host->assign_out(out, h); return 1;
    }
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
              v5 = hx_int(w->framesRendered), v6 = hx_bool(w->glReady),
              v7 = makeStr(w->lastRenderBackend), v8 = makeStr(w->glVersionStr),
              v9 = makeStr(w->glErrorStr), v10 = hx_bool(w->parent() != nullptr);
        g_host->dict_set_str(&d, "objets", &v1);
        g_host->dict_set_str(&d, "triangles", &v2);
        g_host->dict_set_str(&d, "lumieres", &v3);
        g_host->dict_set_str(&d, "particules", &v4);
        g_host->dict_set_str(&d, "images_rendues", &v5);
        g_host->dict_set_str(&d, "opengl_actif", &v6);
        g_host->dict_set_str(&d, "moteur_rendu", &v7);
        g_host->dict_set_str(&d, "version_opengl", &v8);
        g_host->dict_set_str(&d, "erreur_opengl", &v9);
        g_host->dict_set_str(&d, "integre_dans_qt", &v10);
        g_host->release(&v7); g_host->release(&v8); g_host->release(&v9);
        g_host->assign_out(out, d); return 1;
    }
    if (m == "diagnostic_rendu") {
        QImage img = w->captureFrame();
        int nonBlack = 0, distinctColors = 0;
        std::unordered_set<uint32_t> palette;
        int stepX = std::max(1, img.width() / 64);
        int stepY = std::max(1, img.height() / 64);
        for (int y = 0; y < img.height(); y += stepY) {
            for (int x = 0; x < img.width(); x += stepX) {
                QRgb px = img.pixel(x, y);
                int lum = qRed(px) + qGreen(px) + qBlue(px);
                if (lum > 18) ++nonBlack;
                // Quantize slightly to count visually distinct color buckets
                uint32_t bucket = (static_cast<uint32_t>(qRed(px) >> 4) << 8) |
                                  (static_cast<uint32_t>(qGreen(px) >> 4) << 4) |
                                   static_cast<uint32_t>(qBlue(px) >> 4);
                palette.insert(bucket);
            }
        }
        distinctColors = static_cast<int>(palette.size());
        HxVal d = hx_nul(); g_host->make_dict(nullptr, 0, &d);
        HxVal vW = hx_int(img.width()), vH = hx_int(img.height()),
              vNB = hx_int(nonBlack), vDC = hx_int(distinctColors),
              vOk = hx_bool(nonBlack > 100 && distinctColors >= 4),
              vGl = hx_bool(w->glReady),
              vBe = makeStr(w->lastRenderBackend);
        g_host->dict_set_str(&d, "largeur", &vW);
        g_host->dict_set_str(&d, "hauteur", &vH);
        g_host->dict_set_str(&d, "pixels_non_noirs", &vNB);
        g_host->dict_set_str(&d, "couleurs_distinctes", &vDC);
        g_host->dict_set_str(&d, "image_valide", &vOk);
        g_host->dict_set_str(&d, "opengl_actif", &vGl);
        g_host->dict_set_str(&d, "moteur_rendu", &vBe);
        g_host->release(&vBe);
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

static HxVal wrapScene(Hx3DWidget* w) {
    g_scenes.push_back(w);
    auto* sb = new SceneBox{{HX_EXT_WIDGET_MAGIC, static_cast<QWidget*>(w)}, w};
    HxVal h = hx_nul();
    g_host->make_handle("Scene3D", sb, [](void* x){
        auto* s = static_cast<SceneBox*>(x);
        // Only destroy standalone scenes (if embedded in a Qt layout, parent QWidget owns it!)
        if (s && s->w && !s->w->parent() && QCoreApplication::instance()) {
            delete s->w.data();
        }
        delete s;
    }, sceneMethod, nullptr, nullptr, &h);
    return h;
}

static void buildModGraphique3D(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("graphique3d", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("version_moteur", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        g_host->assign_out(out, makeStr("HEXAL 3D Engine " HEXAL_VERSION_STR " (OpenGL 3.3 Core / Qt 6 + OBJ/glTF/GLB)"));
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
        w->bgColor = QColor(QString::fromStdString(argStr(a, n, 3, "fond", "#16213e")));
        g_host->assign_out(out, wrapScene(w));
    });
    reg("creer_scene_reference", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureApp();
        auto* w = new Hx3DWidget();
        w->setWindowTitle(QString::fromStdString(argStr(a, n, 0, "titre", "HEXAL 3D — Scène de référence")));
        w->resize(static_cast<int>(argInt(a, n, 1, "largeur", 800)),
                  static_cast<int>(argInt(a, n, 2, "hauteur", 520)));
        w->bgColor = QColor("#16213e");
        w->showGrid = true;
        w->showAxes = true;

        // Sol éclairé
        auto sol = std::make_shared<Object3D>();
        sol->nom = "sol_reference";
        sol->mesh = buildPlaneMesh(10.0f, 10.0f);
        sol->color = QColor("#2a3b5c");
        sol->position = QVector3D(0.0f, 0.0f, 0.0f);
        w->objects.push_back(sol);

        // Cube texturé damier au centre
        auto cube = std::make_shared<Object3D>();
        cube->nom = "cube_reference";
        cube->mesh = buildCubeMesh(1.5f);
        cube->color = QColor("#38bdf8");
        cube->textureImg = makeCheckerboardTexture(128, QColor("#38bdf8"), QColor("#f59e0b"));
        cube->textureGen = 1;
        cube->position = QVector3D(0.0f, 0.85f, 0.0f);
        cube->rotSpeed = QVector3D(10.0f, 32.0f, 0.0f);
        cube->shininess = 48.0f;
        w->objects.push_back(cube);

        // Lumière directionnelle principale
        w->lights.clear();
        auto lum = std::make_shared<Light3D>();
        lum->type = "directionnelle";
        lum->position = QVector3D(5.0f, 9.0f, 6.0f);
        lum->color = QColor("#fff7ed");
        lum->intensity = 1.15f;
        w->lights.push_back(lum);

        // Caméra orbitale cadrant le cube, le sol, la grille et les axes
        w->camera->position = QVector3D(3.4f, 2.5f, 4.5f);
        w->camera->target = QVector3D(0.0f, 0.65f, 0.0f);
        w->camera->fov = 45.0f;
        w->camera->syncOrbitFromPosition();

        g_host->assign_out(out, wrapScene(w));
    });
}

static void shutdown3D() {
    releaseAllCb3D();
    for (auto& s : g_scenes) {
        if (s) {
            s->onUpdate.reset();
            s->onKey.reset();
            if (!s->parent()) {
                s->close();
                delete s.data();
            }
        }
    }
    g_scenes.clear();
    if (g_ownedApp) {
        delete g_ownedApp;
        g_ownedApp = nullptr;
    }
    g_host = nullptr;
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
