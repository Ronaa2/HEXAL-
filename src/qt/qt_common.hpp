#pragma once

#include "runtime/hx_gui_abi.h"

#include <QApplication>
#include <QColor>
#include <QEasingCurve>
#include <QFont>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QImage>
#include <QMetaObject>
#include <QObject>
#include <QPainter>
#include <QPointer>
#include <QThread>
#include <QVariant>
#include <QVariantMap>
#include <QWidget>

#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace hxqt {

extern const HxHostAPI* g_host;
extern HxRuntimeAPI* g_rt;

// Ensure QApplication exists on the main thread (handles both GUI & offscreen CI mode)
QApplication* ensureQtApp();
void shutdownQtApp();

// ============================================================================
// Host HxVal <-> C++ / Qt Conversion Helpers
// ============================================================================

inline std::string valToStdStr(const HxVal& v) {
    if (!g_host) return "";
    if (v.kind == HX_TEXTE) {
        int64_t len = 0;
        const char* p = g_host->get_str_cstr(&v, &len);
        return p ? std::string(p, static_cast<size_t>(len)) : "";
    }
    HxVal sv = hx_nul();
    g_host->val_to_str(&v, &sv);
    int64_t len = 0;
    const char* p = g_host->get_str_cstr(&sv, &len);
    std::string res = p ? std::string(p, static_cast<size_t>(len)) : "";
    g_host->release(&sv);
    return res;
}

inline QString valToQStr(const HxVal& v) {
    return QString::fromUtf8(valToStdStr(v).c_str());
}

inline HxVal makeStr(const std::string& s) {
    HxVal out = hx_nul();
    if (g_host) g_host->make_str(s.data(), static_cast<int64_t>(s.size()), &out);
    return out;
}

inline HxVal makeQStr(const QString& s) {
    QByteArray b = s.toUtf8();
    HxVal out = hx_nul();
    if (g_host) g_host->make_str(b.constData(), static_cast<int64_t>(b.size()), &out);
    return out;
}

inline bool argVal(const HxVal* args, int64_t argc, int64_t pos, const char* kw, HxVal& out) {
    if (!g_host) return false;
    return g_host->arg_get(args, argc, pos, kw, &out) != 0;
}

inline std::string argStr(const HxVal* args, int64_t argc, int64_t pos, const char* kw, const std::string& def = "") {
    HxVal v = hx_nul();
    if (!argVal(args, argc, pos, kw, v)) return def;
    std::string s = valToStdStr(v);
    g_host->release(&v);
    return s;
}

inline QString argQStr(const HxVal* args, int64_t argc, int64_t pos, const char* kw, const QString& def = QString()) {
    HxVal v = hx_nul();
    if (!argVal(args, argc, pos, kw, v)) return def;
    QString s = valToQStr(v);
    g_host->release(&v);
    return s;
}

inline int64_t argInt(const HxVal* args, int64_t argc, int64_t pos, const char* kw, int64_t def = 0) {
    HxVal v = hx_nul();
    if (!argVal(args, argc, pos, kw, v)) return def;
    int64_t r = def;
    g_host->val_to_int(&v, &r);
    g_host->release(&v);
    return r;
}

inline double argNum(const HxVal* args, int64_t argc, int64_t pos, const char* kw, double def = 0.0) {
    HxVal v = hx_nul();
    if (!argVal(args, argc, pos, kw, v)) return def;
    double r = def;
    g_host->val_to_double(&v, &r);
    g_host->release(&v);
    return r;
}

inline bool argBool(const HxVal* args, int64_t argc, int64_t pos, const char* kw, bool def = false) {
    HxVal v = hx_nul();
    if (!argVal(args, argc, pos, kw, v)) return def;
    bool r = g_host->val_to_bool(&v) != 0;
    g_host->release(&v);
    return r;
}

inline HxVal variantToHxVal(const QVariant& v) {
    if (!v.isValid() || v.isNull()) return hx_nul();
    switch (v.typeId()) {
        case QMetaType::Bool: return hx_bool(v.toBool());
        case QMetaType::Int:
        case QMetaType::LongLong:
        case QMetaType::UInt:
        case QMetaType::ULongLong: return hx_int(v.toLongLong());
        case QMetaType::Double:
        case QMetaType::Float: return hx_float(v.toDouble());
        case QMetaType::QString: return makeQStr(v.toString());
        case QMetaType::QVariantList: {
            QVariantList vl = v.toList();
            std::vector<HxVal> items;
            items.reserve(static_cast<size_t>(vl.size()));
            for (const auto& x : vl) items.push_back(variantToHxVal(x));
            HxVal out = hx_nul();
            g_host->make_list(items.data(), static_cast<int64_t>(items.size()), &out);
            for (auto& x : items) g_host->release(&x);
            return out;
        }
        case QMetaType::QVariantMap: {
            QVariantMap vm = v.toMap();
            HxVal out = hx_nul();
            g_host->make_dict(nullptr, 0, &out);
            for (auto it = vm.constBegin(); it != vm.constEnd(); ++it) {
                HxVal hv = variantToHxVal(it.value());
                QByteArray kb = it.key().toUtf8();
                g_host->dict_set_str(&out, kb.constData(), &hv);
                g_host->release(&hv);
            }
            return out;
        }
        default:
            return makeQStr(v.toString());
    }
}

inline QVariant hxValToVariant(const HxVal& v) {
    switch (v.kind) {
        case HX_NUL: return QVariant();
        case HX_BOOL: return QVariant(v.as.i != 0);
        case HX_ENTIER: return QVariant(static_cast<qlonglong>(v.as.i));
        case HX_DECIMAL: return QVariant(v.as.f);
        case HX_TEXTE: return QVariant(valToQStr(v));
        case HX_LISTE: {
            QVariantList vl;
            int64_t n = g_host->list_len(&v);
            for (int64_t i = 0; i < n; ++i) {
                HxVal item = hx_nul();
                if (g_host->list_get(&v, i, &item)) {
                    vl.append(hxValToVariant(item));
                    g_host->release(&item);
                }
            }
            return vl;
        }
        case HX_DICO: {
            QVariantMap vm;
            int64_t n = g_host->dict_len(&v);
            for (int64_t i = 0; i < n; ++i) {
                HxVal k = hx_nul(), val = hx_nul();
                if (g_host->dict_entry(&v, i, &k, &val)) {
                    vm.insert(valToQStr(k), hxValToVariant(val));
                    g_host->release(&k);
                    g_host->release(&val);
                }
            }
            return vm;
        }
        default:
            return QVariant(valToQStr(v));
    }
}

// Safe retained HEXAL callback holder (auto-released on QObject destruction OR runtime shutdown)
struct HxCallback;
void registerCallback(HxCallback* cb);
void unregisterCallback(HxCallback* cb);
void releaseAllCallbacks();

struct HxCallback {
    HxVal fn = hx_nul();
    HxRuntimeAPI* rt = nullptr;
    explicit HxCallback(HxRuntimeAPI* r, const HxVal& f) : fn(f), rt(r) {
        if (g_host) g_host->retain(&fn);
        registerCallback(this);
    }
    ~HxCallback() {
        unregisterCallback(this);
        releaseNow();
    }
    void releaseNow() {
        if (g_host && fn.kind != HX_NUL) {
            g_host->release(&fn);
        }
        fn = hx_nul();
    }
    HxCallback(const HxCallback&) = delete;
    HxCallback& operator=(const HxCallback&) = delete;

    HxVal invoke(const HxVal* args = nullptr, int64_t argc = 0) const {
        HxVal out = hx_nul();
        if (!g_host || fn.kind != HX_FONCTION) return out;
        HxRuntimeAPI* useRt = rt ? rt : g_rt;
        if (!useRt) return out;
        useRt->has_exception = 0;
        g_host->call_callback(useRt, &fn, args, argc, &out);
        if (useRt->has_exception) {
            useRt->print_unhandled_exc(useRt);
            useRt->clear_exc(useRt);
        }
        return out;
    }
};

// Safe widget handle box using QPointer (immune to Qt parent-child deletion!)
struct WidgetBox {
    QPointer<QObject> obj;
    std::string role;
    bool owned = true;
    // Extra helper layout pointer for windows/containers
    QPointer<QObject> layoutObj;
    QPointer<QWidget> contentWidget;
};

// Helper to wrap any QWidget/QObject in a HEXAL handle
HxVal wrapWidget(QObject* obj, const std::string& role, bool owned = true,
                 QObject* layoutObj = nullptr, QWidget* contentWidget = nullptr);
QWidget* extractWidget(const HxVal& v);
WidgetBox* extractWidgetBox(const HxVal& v);

// Theme stylesheets
QString buildThemeQSS(const std::string& themeName);
QString buildCustomThemeQSS(const HxVal& dictVal);
QEasingCurve::Type parseEasing(const std::string& name);

// ============================================================================
// Qt Quick / QML <-> HEXAL Bridge Object (processed by Qt MOC)
// ============================================================================

class HexalQmlBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap donnees READ donnees NOTIFY donneesChangees)

public:
    explicit HexalQmlBridge(QObject* parent = nullptr) : QObject(parent) {}

    QVariantMap donnees() const { return donnees_; }

    Q_INVOKABLE QVariant obtenir(const QString& cle) const {
        return donnees_.value(cle);
    }

    Q_INVOKABLE void definir(const QString& cle, const QVariant& val) {
        donnees_.insert(cle, val);
        emit donneesChangees();
        emit proprieteChangee(cle, val);
    }

    Q_INVOKABLE void emettre(const QString& nom, const QVariant& payload = QVariant()) {
        auto it = handlers_.find(nom.toStdString());
        if (it != handlers_.end()) {
            for (const auto& cb : it->second) {
                if (payload.isValid() && !payload.isNull()) {
                    HxVal arg = variantToHxVal(payload);
                    HxVal r = cb->invoke(&arg, 1);
                    if (g_host) { g_host->release(&arg); g_host->release(&r); }
                } else {
                    HxVal r = cb->invoke();
                    if (g_host) g_host->release(&r);
                }
            }
        }
    }

    void addHandler(const std::string& name, std::shared_ptr<HxCallback> cb) {
        handlers_[name].push_back(std::move(cb));
    }

signals:
    void donneesChangees();
    void proprieteChangee(const QString& cle, const QVariant& valeur);

private:
    QVariantMap donnees_;
    std::unordered_map<std::string, std::vector<std::shared_ptr<HxCallback>>> handlers_;
};

// ============================================================================
// Interactive 2D Canvas & Chart Widget (for `graphique` module)
// ============================================================================

class HxCanvasWidget : public QWidget {
    Q_OBJECT
public:
    explicit HxCanvasWidget(int w = 500, int h = 320, QWidget* parent = nullptr)
        : QWidget(parent), img_(w, h, QImage::Format_ARGB32) {
        img_.fill(QColor("#1e2030"));
        setMinimumSize(std::min(w, 200), std::min(h, 150));
        resize(w, h);
    }

    QImage& image() { return img_; }
    const QImage& image() const { return img_; }

    void resizeCanvas(int w, int h) {
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        QImage next(w, h, QImage::Format_ARGB32);
        next.fill(QColor("#1e2030"));
        QPainter p(&next);
        p.drawImage(0, 0, img_);
        img_ = std::move(next);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(rect(), img_);
    }

private:
    QImage img_;
};

// Canvas/Chart method dispatch (implemented in qt_media_db.cpp)
int dispatchCanvasMethod(HxCanvasWidget* cv, HxRuntimeAPI* rt, const std::string& m,
                         const HxVal* args, int64_t argc, HxVal* out);

// Module builders implemented across qt_widgets_anim.cpp & qt_media_db.cpp
void buildModInterface(HxRuntimeAPI* rt, HxVal* outMod);
void buildModFenetres(HxRuntimeAPI* rt, HxVal* outMod);
void buildModNotifications(HxRuntimeAPI* rt, HxVal* outMod);
void buildModPressePapiers(HxRuntimeAPI* rt, HxVal* outMod);
void buildModAudio(HxRuntimeAPI* rt, HxVal* outMod);
void buildModImages(HxRuntimeAPI* rt, HxVal* outMod);
void buildModGraphique(HxRuntimeAPI* rt, HxVal* outMod);
void buildModBaseDeDonnees(HxRuntimeAPI* rt, HxVal* outMod);

} // namespace hxqt
