#include "qt/qt_common.hpp"
#include "common/hx_version.hpp"

#include <QAbstractAnimation>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDate>
#include <QDateEdit>
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QParallelAnimationGroup>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWidget>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSequentialAnimationGroup>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleFactory>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryFile>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <sstream>
#include <unordered_set>

namespace hxqt {

const HxHostAPI* g_host = nullptr;
HxRuntimeAPI* g_rt = nullptr;

static std::mutex g_cbMtx;
static std::unordered_set<HxCallback*> g_liveCallbacks;

void registerCallback(HxCallback* cb) {
    if (!cb) return;
    std::lock_guard<std::mutex> lk(g_cbMtx);
    g_liveCallbacks.insert(cb);
}

void unregisterCallback(HxCallback* cb) {
    if (!cb) return;
    std::lock_guard<std::mutex> lk(g_cbMtx);
    g_liveCallbacks.erase(cb);
}

void releaseAllCallbacks() {
    std::vector<HxCallback*> cbs;
    {
        std::lock_guard<std::mutex> lk(g_cbMtx);
        cbs.assign(g_liveCallbacks.begin(), g_liveCallbacks.end());
    }
    for (HxCallback* cb : cbs) {
        if (cb) cb->releaseNow();
    }
}

static std::unique_ptr<QApplication> g_ownedApp;
static int g_qtArgc = 1;
static char g_qtArg0[] = "hexal";
static char* g_qtArgv[] = { g_qtArg0, nullptr };
static QPointer<QSystemTrayIcon> g_trayIcon;

// Event filter for close events & drag-and-drop on any widget
class HxEventFilter : public QObject {
public:
    std::shared_ptr<HxCallback> onClose;
    std::shared_ptr<HxCallback> onDrop;

    explicit HxEventFilter(QObject* parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override {
        if (ev->type() == QEvent::Close && onClose) {
            HxVal r = onClose->invoke();
            if (g_host) g_host->release(&r);
        } else if (ev->type() == QEvent::DragEnter && onDrop) {
            auto* de = static_cast<QDragEnterEvent*>(ev);
            if (de->mimeData()->hasUrls() || de->mimeData()->hasText()) {
                de->acceptProposedAction();
                return true;
            }
        } else if (ev->type() == QEvent::Drop && onDrop) {
            auto* de = static_cast<QDropEvent*>(ev);
            std::vector<HxVal> items;
            if (de->mimeData()->hasUrls()) {
                for (const QUrl& u : de->mimeData()->urls()) {
                    items.push_back(makeQStr(u.isLocalFile() ? u.toLocalFile() : u.toString()));
                }
            } else if (de->mimeData()->hasText()) {
                items.push_back(makeQStr(de->mimeData()->text()));
            }
            HxVal listVal = hx_nul();
            g_host->make_list(items.data(), static_cast<int64_t>(items.size()), &listVal);
            for (auto& x : items) g_host->release(&x);
            HxVal r = onDrop->invoke(&listVal, 1);
            g_host->release(&listVal);
            g_host->release(&r);
            de->acceptProposedAction();
            return true;
        }
        return QObject::eventFilter(obj, ev);
    }
};

static HxEventFilter* getOrCreateFilter(QWidget* w) {
    auto* f = static_cast<HxEventFilter*>(w->findChild<QObject*>("__hx_evfilter", Qt::FindDirectChildrenOnly));
    if (!f) {
        f = new HxEventFilter(w);
        f->setObjectName("__hx_evfilter");
        w->installEventFilter(f);
    }
    return f;
}

QApplication* ensureQtApp() {
    if (auto* existing = qobject_cast<QApplication*>(QCoreApplication::instance())) {
        return existing;
    }
    // Strictly bind Qt plugin resolution to bundled QT_PLUGIN_PATH when set
    // (prevents Qt6Core.dll from falling back to compile-time host C:/Qt/... paths!).
    if (const char* pp = std::getenv("QT_PLUGIN_PATH"); pp && *pp) {
        QCoreApplication::setLibraryPaths(QStringList{QString::fromUtf8(pp)});
    }
    if (!std::getenv("QT_QUICK_CONTROLS_STYLE")) {
        qputenv("QT_QUICK_CONTROLS_STYLE", "Fusion");
    }
    QApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
    g_ownedApp = std::make_unique<QApplication>(g_qtArgc, g_qtArgv);
    g_ownedApp->setApplicationName("HEXAL");
    g_ownedApp->setApplicationVersion(HEXAL_VERSION_STR);
    if (QStyleFactory::keys().contains("Fusion")) {
        g_ownedApp->setStyle(QStyleFactory::create("Fusion"));
    }
    g_ownedApp->setStyleSheet(buildThemeQSS("sombre"));
    return g_ownedApp.get();
}

void shutdownQtApp() {
    // 1. Release EVERY retained HEXAL closure callback FIRST (breaks Qt widget <-> closure ARC cycles!)
    releaseAllCallbacks();
    if (g_ownedApp) {
        if (g_trayIcon) {
            g_trayIcon->hide();
            delete g_trayIcon.data();
            g_trayIcon = nullptr;
        }
        const auto tops = QApplication::topLevelWidgets();
        for (QWidget* w : tops) {
            if (w) {
                w->hide();
                delete w;
            }
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCoreApplication::processEvents();
        g_ownedApp.reset();
    }
    // 2. Final pass in case widget destructors triggered anything else
    releaseAllCallbacks();
    g_host = nullptr;
    g_rt = nullptr;
}

// ============================================================================
// Design System & Themes
// ============================================================================

QString buildThemeQSS(const std::string& themeName) {
    if (themeName == "clair" || themeName == "light") {
        return R"(
QWidget {
    background-color: #f5f7fb;
    color: #1e2433;
    font-family: "Segoe UI", "Inter", "Cantarell", "Helvetica Neue", sans-serif;
    font-size: 10.5pt;
}
QMainWindow, QDialog { background-color: #f5f7fb; }
QFrame#hx_carte {
    background-color: #ffffff;
    border: 1px solid #dde3ee;
    border-radius: 12px;
}
QPushButton {
    background-color: #2563eb;
    color: #ffffff;
    border: none;
    border-radius: 8px;
    padding: 8px 16px;
    font-weight: 600;
}
QPushButton:hover { background-color: #1d4ed8; }
QPushButton:pressed { background-color: #1e40af; }
QPushButton:disabled { background-color: #cbd5e1; color: #64748b; }
QLineEdit, QPlainTextEdit, QSpinBox, QDateEdit, QComboBox {
    background-color: #ffffff;
    color: #1e2433;
    border: 1px solid #cbd5e1;
    border-radius: 7px;
    padding: 6px 10px;
}
QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus {
    border: 2px solid #2563eb;
}
QTableWidget, QListWidget, QTreeWidget {
    background-color: #ffffff;
    alternate-background-color: #f8fafc;
    color: #1e2433;
    border: 1px solid #dde3ee;
    border-radius: 8px;
    gridline-color: #e2e8f0;
}
QHeaderView::section {
    background-color: #eef2f7;
    color: #334155;
    padding: 6px 8px;
    border: none;
    border-bottom: 1px solid #cbd5e1;
    font-weight: 600;
}
QTabWidget::pane {
    border: 1px solid #dde3ee;
    border-radius: 8px;
    background-color: #ffffff;
}
QTabBar::tab {
    background-color: #e2e8f0;
    color: #334155;
    padding: 8px 16px;
    border-top-left-radius: 6px;
    border-top-right-radius: 6px;
    margin-right: 2px;
}
QTabBar::tab:selected {
    background-color: #ffffff;
    color: #2563eb;
    font-weight: 600;
}
QProgressBar {
    background-color: #e2e8f0;
    border: none;
    border-radius: 6px;
    text-align: center;
    color: #1e2433;
    min-height: 16px;
}
QProgressBar::chunk {
    background-color: #2563eb;
    border-radius: 6px;
}
QMenuBar, QToolBar {
    background-color: #ffffff;
    border-bottom: 1px solid #dde3ee;
    spacing: 6px;
    padding: 4px;
}
QMenu {
    background-color: #ffffff;
    border: 1px solid #cbd5e1;
    border-radius: 6px;
    padding: 4px;
}
QMenu::item:selected { background-color: #2563eb; color: #ffffff; border-radius: 4px; }
QStatusBar { background-color: #eef2f7; color: #475569; }
QScrollBar:vertical { background: #f1f5f9; width: 10px; border-radius: 5px; }
QScrollBar::handle:vertical { background: #cbd5e1; border-radius: 5px; min-height: 24px; }
)";
    }
    // Default: modern dark theme ("sombre")
    return R"(
QWidget {
    background-color: #141824;
    color: #e6edf7;
    font-family: "Segoe UI", "Inter", "Cantarell", "Helvetica Neue", sans-serif;
    font-size: 10.5pt;
}
QMainWindow, QDialog { background-color: #141824; }
QFrame#hx_carte {
    background-color: #1c2233;
    border: 1px solid #2b354d;
    border-radius: 12px;
}
QPushButton {
    background-color: #4f7cff;
    color: #ffffff;
    border: none;
    border-radius: 8px;
    padding: 8px 16px;
    font-weight: 600;
}
QPushButton:hover { background-color: #638cff; }
QPushButton:pressed { background-color: #3a64e0; }
QPushButton:disabled { background-color: #2c3448; color: #6c7a96; }
QLineEdit, QPlainTextEdit, QSpinBox, QDateEdit, QComboBox {
    background-color: #1c2233;
    color: #e6edf7;
    border: 1px solid #303b54;
    border-radius: 7px;
    padding: 6px 10px;
    selection-background-color: #4f7cff;
}
QLineEdit:focus, QPlainTextEdit:focus, QComboBox:focus {
    border: 2px solid #4f7cff;
}
QTableWidget, QListWidget, QTreeWidget {
    background-color: #1a2030;
    alternate-background-color: #20273b;
    color: #e6edf7;
    border: 1px solid #2b354d;
    border-radius: 8px;
    gridline-color: #283148;
}
QTableWidget::item:selected, QListWidget::item:selected, QTreeWidget::item:selected {
    background-color: #3352a6;
    color: #ffffff;
}
QHeaderView::section {
    background-color: #222a3f;
    color: #b7c5e3;
    padding: 6px 8px;
    border: none;
    border-bottom: 1px solid #303b54;
    font-weight: 600;
}
QTabWidget::pane {
    border: 1px solid #2b354d;
    border-radius: 8px;
    background-color: #1a2030;
}
QTabBar::tab {
    background-color: #1c2233;
    color: #9ba8c7;
    padding: 8px 16px;
    border-top-left-radius: 6px;
    border-top-right-radius: 6px;
    margin-right: 2px;
}
QTabBar::tab:selected {
    background-color: #26314c;
    color: #ffffff;
    font-weight: 600;
}
QProgressBar {
    background-color: #232b40;
    border: none;
    border-radius: 6px;
    text-align: center;
    color: #ffffff;
    min-height: 16px;
}
QProgressBar::chunk {
    background-color: #4f7cff;
    border-radius: 6px;
}
QSlider::groove:horizontal {
    height: 6px;
    background: #2b354d;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    background: #4f7cff;
    width: 16px;
    height: 16px;
    margin: -5px 0;
    border-radius: 8px;
}
QMenuBar, QToolBar {
    background-color: #1a2030;
    border-bottom: 1px solid #2b354d;
    spacing: 6px;
    padding: 4px;
}
QMenu {
    background-color: #1c2233;
    border: 1px solid #303b54;
    border-radius: 6px;
    padding: 4px;
}
QMenu::item:selected { background-color: #4f7cff; color: #ffffff; border-radius: 4px; }
QStatusBar { background-color: #1a2030; color: #9ba8c7; }
QScrollBar:vertical { background: #141824; width: 10px; border-radius: 5px; }
QScrollBar::handle:vertical { background: #323e59; border-radius: 5px; min-height: 24px; }
)";
}

QString buildCustomThemeQSS(const HxVal& dictVal) {
    auto getTok = [&](const char* k, const std::string& def) {
        HxVal v = hx_nul();
        if (g_host->dict_get_str(&dictVal, k, &v)) {
            std::string s = valToStdStr(v);
            g_host->release(&v);
            return s;
        }
        return def;
    };
    std::string bg = getTok("fond", "#141824");
    std::string surface = getTok("surface", "#1c2233");
    std::string fg = getTok("texte", "#e6edf7");
    std::string accent = getTok("accent", "#4f7cff");
    std::string border = getTok("bordure", "#2b354d");
    std::string radius = getTok("rayon", "8");
    std::string font = getTok("police", "Segoe UI");
    std::string fontSize = getTok("taille_police", "10.5");

    std::ostringstream ss;
    ss << "QWidget { background-color: " << bg << "; color: " << fg
       << "; font-family: \"" << font << "\", sans-serif; font-size: " << fontSize << "pt; }\n"
       << "QFrame#hx_carte { background-color: " << surface << "; border: 1px solid " << border << "; border-radius: " << radius << "px; }\n"
       << "QPushButton { background-color: " << accent << "; color: #ffffff; border: none; border-radius: " << radius << "px; padding: 8px 16px; font-weight: 600; }\n"
       << "QLineEdit, QPlainTextEdit, QComboBox, QSpinBox, QTableWidget, QListWidget, QTreeWidget { background-color: " << surface
       << "; color: " << fg << "; border: 1px solid " << border << "; border-radius: " << radius << "px; padding: 6px; }\n";
    return QString::fromStdString(ss.str());
}

QEasingCurve::Type parseEasing(const std::string& name) {
    if (name == "lineaire" || name == "linear") return QEasingCurve::Linear;
    if (name == "ease_in" || name == "entree") return QEasingCurve::InCubic;
    if (name == "ease_out" || name == "sortie") return QEasingCurve::OutCubic;
    if (name == "ease_in_out" || name == "entree_sortie") return QEasingCurve::InOutCubic;
    if (name == "rebond" || name == "bounce") return QEasingCurve::OutBounce;
    if (name == "elastique" || name == "elastic") return QEasingCurve::OutElastic;
    if (name == "back" || name == "retour") return QEasingCurve::OutBack;
    return QEasingCurve::OutCubic;
}

// ============================================================================
// Animation Handle Wrapper
// ============================================================================

struct AnimBox {
    QPointer<QAbstractAnimation> anim;
    bool owned = true;
};

static void animDestroy(void* ptr) {
    auto* ab = static_cast<AnimBox*>(ptr);
    if (ab) {
        if (ab->owned && ab->anim && !ab->anim->parent() && QCoreApplication::instance()) {
            ab->anim->stop();
            delete ab->anim.data();
        }
        delete ab;
    }
}

static int animMethod(HxRuntimeAPI* rt, void* ptr, const char*, const char* method,
                      const HxVal* args, int64_t argc, HxVal* out) {
    auto* ab = static_cast<AnimBox*>(ptr);
    if (!ab || !ab->anim) { g_host->assign_out(out, hx_nul()); return 1; }
    std::string m(method);
    if (m == "demarrer" || m == "lancer") { ab->anim->start(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "pauser") { ab->anim->pause(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "reprendre") { ab->anim->resume(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "stopper" || m == "arreter") { ab->anim->stop(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "en_cours") { g_host->assign_out(out, hx_bool(ab->anim->state() == QAbstractAnimation::Running)); return 1; }
    if (m == "duree") { g_host->assign_out(out, hx_int(ab->anim->duration())); return 1; }
    if (m == "quand_termine") {
        HxVal fn = hx_nul();
        if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCallback>(rt, fn);
            g_host->release(&fn);
            QObject::connect(ab->anim.data(), &QAbstractAnimation::finished, ab->anim.data(), [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            });
        } else {
            g_host->release(&fn);
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    return 0;
}

static HxVal wrapAnim(QAbstractAnimation* anim) {
    auto* ab = new AnimBox{anim, true};
    HxVal out = hx_nul();
    g_host->make_handle("Animation", ab, animDestroy, animMethod, nullptr, nullptr, &out);
    return out;
}

// ============================================================================
// Timer Handle Wrapper
// ============================================================================

struct TimerBox {
    QPointer<QTimer> timer;
};

static void timerDestroy(void* ptr) {
    auto* tb = static_cast<TimerBox*>(ptr);
    if (tb) {
        if (tb->timer && QCoreApplication::instance()) {
            tb->timer->stop();
            tb->timer->deleteLater();
        }
        delete tb;
    }
}

static int timerMethod(HxRuntimeAPI*, void* ptr, const char*, const char* method,
                       const HxVal* args, int64_t argc, HxVal* out) {
    auto* tb = static_cast<TimerBox*>(ptr);
    if (!tb || !tb->timer) { g_host->assign_out(out, hx_nul()); return 1; }
    std::string m(method);
    if (m == "arreter" || m == "stopper") { tb->timer->stop(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "demarrer") {
        if (argc >= 1) tb->timer->start(static_cast<int>(argInt(args, argc, 0, "intervalle", tb->timer->interval())));
        else tb->timer->start();
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "est_actif") { g_host->assign_out(out, hx_bool(tb->timer->isActive())); return 1; }
    if (m == "definir_intervalle") {
        tb->timer->setInterval(static_cast<int>(argInt(args, argc, 0, "ms", 1000)));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    return 0;
}

// ============================================================================
// WidgetBox Extraction & Destruction
// ============================================================================

WidgetBox* extractWidgetBox(const HxVal& v) {
    if (!g_host || v.kind != HX_HANDLE) return nullptr;
    return static_cast<WidgetBox*>(g_host->get_handle_ptr(&v, "QtWidget"));
}

QWidget* extractWidget(const HxVal& v) {
    auto* wb = extractWidgetBox(v);
    if (wb && wb->obj) return qobject_cast<QWidget*>(wb->obj.data());
    // Support embedding external native widgets (e.g. `Viewport3D` / `Scene3D` from hexal_3d)
    if (g_host && v.kind == HX_HANDLE) {
        const char* tags[] = {"Viewport3D", "Scene3D"};
        for (const char* tag : tags) {
            if (void* p = g_host->get_handle_ptr(&v, tag)) {
                auto* hdr = static_cast<HxExternalWidgetHeader*>(p);
                if (hdr->magic == HX_EXT_WIDGET_MAGIC && hdr->qwidget_ptr) {
                    return static_cast<QWidget*>(hdr->qwidget_ptr);
                }
            }
        }
    }
    return nullptr;
}

static void widgetDestroy(void* ptr) {
    auto* wb = static_cast<WidgetBox*>(ptr);
    if (!wb) return;
    if (wb->owned && wb->obj && !wb->obj->parent() && QCoreApplication::instance()) {
        if (QThread::currentThread() && QThread::currentThread()->loopLevel() > 0) {
            wb->obj->deleteLater();
        } else {
            delete wb->obj.data();
        }
    }
    delete wb;
}

// Helper: create a real QPropertyAnimation/QVariantAnimation for any QWidget
static QAbstractAnimation* createWidgetAnimation(QWidget* w, HxRuntimeAPI* rt, const HxVal* args, int64_t argc) {
    std::string prop = argStr(args, argc, 0, "propriete", "opacite");
    int duration = static_cast<int>(argInt(args, argc, 2, "duree", 300));
    std::string curveName = argStr(args, argc, 3, "courbe", "ease_out");
    bool autoStart = argBool(args, argc, -1, "auto_demarrer", true);
    QEasingCurve::Type ease = parseEasing(curveName);

    QAbstractAnimation* anim = nullptr;

    if (prop == "opacite" || prop == "opacity") {
        double targetVal = std::clamp(argNum(args, argc, 1, "valeur", 1.0), 0.0, 1.0);
        if (w->isWindow()) {
            auto* pa = new QPropertyAnimation(w, "windowOpacity", w);
            double startVal = argNum(args, argc, -1, "debut", w->windowOpacity());
            pa->setStartValue(startVal);
            pa->setEndValue(targetVal);
            pa->setDuration(duration);
            pa->setEasingCurve(ease);
            anim = pa;
        } else {
            auto* eff = qobject_cast<QGraphicsOpacityEffect*>(w->graphicsEffect());
            if (!eff) {
                eff = new QGraphicsOpacityEffect(w);
                eff->setOpacity(1.0);
                w->setGraphicsEffect(eff);
            }
            auto* pa = new QPropertyAnimation(eff, "opacity", w);
            double startVal = argNum(args, argc, -1, "debut", eff->opacity());
            pa->setStartValue(startVal);
            pa->setEndValue(targetVal);
            pa->setDuration(duration);
            pa->setEasingCurve(ease);
            anim = pa;
        }
    } else if (prop == "largeur" || prop == "width") {
        int targetW = static_cast<int>(argInt(args, argc, 1, "valeur", w->width()));
        auto* pa = new QPropertyAnimation(w, "minimumWidth", w);
        pa->setStartValue(static_cast<int>(argInt(args, argc, -1, "debut", w->width())));
        pa->setEndValue(targetW);
        pa->setDuration(duration);
        pa->setEasingCurve(ease);
        anim = pa;
    } else if (prop == "hauteur" || prop == "height") {
        int targetH = static_cast<int>(argInt(args, argc, 1, "valeur", w->height()));
        auto* pa = new QPropertyAnimation(w, "minimumHeight", w);
        pa->setStartValue(static_cast<int>(argInt(args, argc, -1, "debut", w->height())));
        pa->setEndValue(targetH);
        pa->setDuration(duration);
        pa->setEasingCurve(ease);
        anim = pa;
    } else if (prop == "x") {
        int tx = static_cast<int>(argInt(args, argc, 1, "valeur", w->x()));
        auto* pa = new QPropertyAnimation(w, "pos", w);
        pa->setStartValue(w->pos());
        pa->setEndValue(QPoint(tx, w->y()));
        pa->setDuration(duration);
        pa->setEasingCurve(ease);
        anim = pa;
    } else if (prop == "y") {
        int ty = static_cast<int>(argInt(args, argc, 1, "valeur", w->y()));
        auto* pa = new QPropertyAnimation(w, "pos", w);
        pa->setStartValue(w->pos());
        pa->setEndValue(QPoint(w->x(), ty));
        pa->setDuration(duration);
        pa->setEasingCurve(ease);
        anim = pa;
    } else if (prop == "zoom" || prop == "taille" || prop == "geometrie") {
        double scale = argNum(args, argc, 1, "valeur", 1.1);
        QRect g = w->geometry();
        int nw = std::max(10, static_cast<int>(std::round(g.width() * scale)));
        int nh = std::max(10, static_cast<int>(std::round(g.height() * scale)));
        auto* pa = new QPropertyAnimation(w, "geometry", w);
        pa->setStartValue(g);
        pa->setEndValue(QRect(g.x(), g.y(), nw, nh));
        pa->setDuration(duration);
        pa->setEasingCurve(ease);
        anim = pa;
    } else if (prop == "couleur_fond" || prop == "couleur") {
        QColor endCol(argQStr(args, argc, 1, "valeur", "#4f7cff"));
        QColor startCol(argQStr(args, argc, -1, "debut", "#26314c"));
        auto* va = new QVariantAnimation(w);
        va->setStartValue(startCol);
        va->setEndValue(endCol);
        va->setDuration(duration);
        va->setEasingCurve(ease);
        QPointer<QWidget> wp(w);
        QObject::connect(va, &QVariantAnimation::valueChanged, w, [wp](const QVariant& val) {
            if (!wp) return;
            QColor c = val.value<QColor>();
            wp->setStyleSheet(QString("background-color: %1;").arg(c.name(QColor::HexArgb)));
        });
        anim = va;
    } else {
        // Generic QObject property animation
        HxVal val = hx_nul();
        QVariant endV;
        if (argVal(args, argc, 1, "valeur", val)) {
            endV = hxValToVariant(val);
            g_host->release(&val);
        }
        auto* pa = new QPropertyAnimation(w, QByteArray(prop.c_str()), w);
        pa->setEndValue(endV);
        pa->setDuration(duration);
        pa->setEasingCurve(ease);
        anim = pa;
    }

    HxVal doneFn = hx_nul();
    if (argVal(args, argc, -1, "quand_termine", doneFn) && doneFn.kind == HX_FONCTION) {
        auto cb = std::make_shared<HxCallback>(rt, doneFn);
        QObject::connect(anim, &QAbstractAnimation::finished, anim, [cb]() {
            HxVal r = cb->invoke();
            if (g_host) g_host->release(&r);
        });
    }
    g_host->release(&doneFn);

    if (autoStart) anim->start();
    return anim;
}

// ============================================================================
// Unified Widget Method & Attribute Dispatcher
// ============================================================================

static int widgetAttrGet(HxRuntimeAPI*, void* ptr, const char*, const char* attr, HxVal* out) {
    auto* wb = static_cast<WidgetBox*>(ptr);
    if (!wb || !wb->obj) { g_host->assign_out(out, hx_nul()); return 1; }
    std::string a(attr);
    auto* w = qobject_cast<QWidget*>(wb->obj.data());

    if (a == "role" || a == "type_widget") { g_host->assign_out(out, makeStr(wb->role)); return 1; }
    if (w) {
        if (a == "titre") { g_host->assign_out(out, makeQStr(w->windowTitle())); return 1; }
        if (a == "visible") { g_host->assign_out(out, hx_bool(w->isVisible())); return 1; }
        if (a == "actif") { g_host->assign_out(out, hx_bool(w->isEnabled())); return 1; }
        if (a == "largeur") { g_host->assign_out(out, hx_int(w->width())); return 1; }
        if (a == "hauteur") { g_host->assign_out(out, hx_int(w->height())); return 1; }
        if (a == "opacite") {
            if (auto* eff = qobject_cast<QGraphicsOpacityEffect*>(w->graphicsEffect())) {
                g_host->assign_out(out, hx_float(eff->opacity()));
            } else {
                g_host->assign_out(out, hx_float(w->windowOpacity()));
            }
            return 1;
        }
        if (a == "texte") {
            if (auto* l = qobject_cast<QLabel*>(w)) { g_host->assign_out(out, makeQStr(l->text())); return 1; }
            if (auto* b = qobject_cast<QAbstractButton*>(w)) { g_host->assign_out(out, makeQStr(b->text())); return 1; }
            if (auto* le = qobject_cast<QLineEdit*>(w)) { g_host->assign_out(out, makeQStr(le->text())); return 1; }
            if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) { g_host->assign_out(out, makeQStr(pe->toPlainText())); return 1; }
            if (auto* cb = qobject_cast<QComboBox*>(w)) { g_host->assign_out(out, makeQStr(cb->currentText())); return 1; }
        }
        if (a == "valeur") {
            if (auto* cb = qobject_cast<QAbstractButton*>(w)) { g_host->assign_out(out, hx_bool(cb->isChecked())); return 1; }
            if (auto* pb = qobject_cast<QProgressBar*>(w)) { g_host->assign_out(out, hx_int(pb->value())); return 1; }
            if (auto* sl = qobject_cast<QSlider*>(w)) { g_host->assign_out(out, hx_int(sl->value())); return 1; }
            if (auto* sp = qobject_cast<QSpinBox*>(w)) { g_host->assign_out(out, hx_int(sp->value())); return 1; }
            if (auto* de = qobject_cast<QDateEdit*>(w)) { g_host->assign_out(out, makeQStr(de->date().toString(Qt::ISODate))); return 1; }
            if (auto* le = qobject_cast<QLineEdit*>(w)) { g_host->assign_out(out, makeQStr(le->text())); return 1; }
            if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) { g_host->assign_out(out, makeQStr(pe->toPlainText())); return 1; }
            if (auto* cm = qobject_cast<QComboBox*>(w)) { g_host->assign_out(out, makeQStr(cm->currentText())); return 1; }
        }
        if (a == "coche") {
            if (auto* b = qobject_cast<QAbstractButton*>(w)) { g_host->assign_out(out, hx_bool(b->isChecked())); return 1; }
        }
    }
    return 0;
}

static int widgetAttrSet(HxRuntimeAPI*, void* ptr, const char*, const char* attr, const HxVal* val) {
    auto* wb = static_cast<WidgetBox*>(ptr);
    if (!wb || !wb->obj) return 1;
    std::string a(attr);
    auto* w = qobject_cast<QWidget*>(wb->obj.data());
    if (!w) return 0;

    if (a == "titre") { w->setWindowTitle(valToQStr(*val)); return 1; }
    if (a == "visible") { w->setVisible(g_host->val_to_bool(val) != 0); return 1; }
    if (a == "actif") { w->setEnabled(g_host->val_to_bool(val) != 0); return 1; }
    if (a == "largeur") { int64_t n = w->width(); g_host->val_to_int(val, &n); w->resize(static_cast<int>(n), w->height()); return 1; }
    if (a == "hauteur") { int64_t n = w->height(); g_host->val_to_int(val, &n); w->resize(w->width(), static_cast<int>(n)); return 1; }
    if (a == "style") { w->setStyleSheet(valToQStr(*val)); return 1; }
    if (a == "opacite") {
        double d = 1.0; g_host->val_to_double(val, &d);
        if (w->isWindow()) w->setWindowOpacity(std::clamp(d, 0.0, 1.0));
        else {
            auto* eff = qobject_cast<QGraphicsOpacityEffect*>(w->graphicsEffect());
            if (!eff) { eff = new QGraphicsOpacityEffect(w); w->setGraphicsEffect(eff); }
            eff->setOpacity(std::clamp(d, 0.0, 1.0));
        }
        return 1;
    }
    if (a == "texte") {
        QString s = valToQStr(*val);
        if (auto* l = qobject_cast<QLabel*>(w)) { l->setText(s); return 1; }
        if (auto* b = qobject_cast<QAbstractButton*>(w)) { b->setText(s); return 1; }
        if (auto* le = qobject_cast<QLineEdit*>(w)) { le->setText(s); return 1; }
        if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) { pe->setPlainText(s); return 1; }
    }
    if (a == "valeur") {
        int64_t iv = 0; g_host->val_to_int(val, &iv);
        if (auto* b = qobject_cast<QAbstractButton*>(w)) { b->setChecked(g_host->val_to_bool(val) != 0); return 1; }
        if (auto* pb = qobject_cast<QProgressBar*>(w)) { pb->setValue(static_cast<int>(iv)); return 1; }
        if (auto* sl = qobject_cast<QSlider*>(w)) { sl->setValue(static_cast<int>(iv)); return 1; }
        if (auto* sp = qobject_cast<QSpinBox*>(w)) { sp->setValue(static_cast<int>(iv)); return 1; }
        if (auto* de = qobject_cast<QDateEdit*>(w)) { de->setDate(QDate::fromString(valToQStr(*val), Qt::ISODate)); return 1; }
        if (auto* le = qobject_cast<QLineEdit*>(w)) { le->setText(valToQStr(*val)); return 1; }
        if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) { pe->setPlainText(valToQStr(*val)); return 1; }
    }
    return 0;
}

static int widgetMethod(HxRuntimeAPI* rt, void* ptr, const char*, const char* method,
                        const HxVal* args, int64_t argc, HxVal* out) {
    auto* wb = static_cast<WidgetBox*>(ptr);
    if (!wb || !wb->obj) {
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    std::string m(method);
    auto* w = qobject_cast<QWidget*>(wb->obj.data());
    auto* qv = qobject_cast<QQuickView*>(wb->obj.data());
    auto* qqw = qobject_cast<QQuickWidget*>(wb->obj.data());

    // --- Qt Quick / QML View & Widget Methods ---
    if (qv || qqw) {
        auto* bridge = wb->obj->findChild<HexalQmlBridge*>("__hx_qml_bridge");
        QObject* rootObj = qv ? static_cast<QObject*>(qv->rootObject()) : static_cast<QObject*>(qqw->rootObject());
        if (m == "definir_propriete") {
            QString k = argQStr(args, argc, 0, "nom");
            HxVal hv = hx_nul();
            if (argVal(args, argc, 1, "valeur", hv)) {
                QVariant qval = hxValToVariant(hv);
                g_host->release(&hv);
                if (bridge) bridge->definir(k, qval);
                if (rootObj) rootObj->setProperty(k.toUtf8().constData(), qval);
            }
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "obtenir_propriete") {
            QString k = argQStr(args, argc, 0, "nom");
            QVariant qval;
            if (rootObj && rootObj->property(k.toUtf8().constData()).isValid()) {
                qval = rootObj->property(k.toUtf8().constData());
            } else if (bridge) {
                qval = bridge->obtenir(k);
            }
            g_host->assign_out(out, variantToHxVal(qval));
            return 1;
        }
        if (m == "connecter_signal") {
            std::string sig = argStr(args, argc, 0, "signal");
            HxVal fn = hx_nul();
            if (argVal(args, argc, 1, "fonction", fn) && fn.kind == HX_FONCTION && bridge) {
                bridge->addHandler(sig, std::make_shared<HxCallback>(rt, fn));
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "emettre_test") {
            QString sig = argQStr(args, argc, 0, "signal");
            HxVal pv = hx_nul();
            QVariant payload;
            if (argVal(args, argc, 1, "valeur", pv)) { payload = hxValToVariant(pv); g_host->release(&pv); }
            if (bridge) bridge->emettre(sig, payload);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "appeler_qml") {
            std::string fnName = argStr(args, argc, 0, "methode");
            QVariant retVal;
            if (rootObj) {
                int64_t pc = g_host->arg_pos_count(args, argc);
                if (pc <= 1) {
                    QMetaObject::invokeMethod(rootObj, fnName.c_str(), Q_RETURN_ARG(QVariant, retVal));
                } else if (pc == 2) {
                    QVariant a1 = hxValToVariant(args[1]);
                    QMetaObject::invokeMethod(rootObj, fnName.c_str(), Q_RETURN_ARG(QVariant, retVal), Q_ARG(QVariant, a1));
                } else {
                    QVariant a1 = hxValToVariant(args[1]), a2 = hxValToVariant(args[2]);
                    QMetaObject::invokeMethod(rootObj, fnName.c_str(), Q_RETURN_ARG(QVariant, retVal), Q_ARG(QVariant, a1), Q_ARG(QVariant, a2));
                }
            }
            g_host->assign_out(out, variantToHxVal(retVal));
            return 1;
        }
        if (qv) {
            if (m == "afficher") { qv->show(); g_host->assign_out(out, hx_nul()); return 1; }
            if (m == "cacher") { qv->hide(); g_host->assign_out(out, hx_nul()); return 1; }
            if (m == "fermer") { qv->close(); g_host->assign_out(out, hx_nul()); return 1; }
            if (m == "definir_titre") { qv->setTitle(argQStr(args, argc, 0, "titre")); g_host->assign_out(out, hx_nul()); return 1; }
            if (m == "redimensionner") { qv->resize(static_cast<int>(argInt(args, argc, 0, "largeur", 800)), static_cast<int>(argInt(args, argc, 1, "hauteur", 600))); g_host->assign_out(out, hx_nul()); return 1; }
            if (m == "est_pret") { g_host->assign_out(out, hx_bool(qv->status() == QQuickView::Ready)); return 1; }
            if (m == "recharger") {
                QUrl srcUrl = qv->source();
                if (!srcUrl.isEmpty()) {
                    qv->setSource(QUrl());
                    qv->engine()->clearComponentCache();
                    qv->setSource(srcUrl);
                }
                g_host->assign_out(out, hx_bool(qv->status() == QQuickView::Ready));
                return 1;
            }
            if (m == "activer_rechargement_chaud") {
                QString qmlPath = argQStr(args, argc, 0, "chemin");
                if (qmlPath.isEmpty()) qmlPath = qv->source().toLocalFile();
                if (!qmlPath.isEmpty() && QFileInfo::exists(qmlPath)) {
                    auto* watcher = new QFileSystemWatcher(QStringList{qmlPath}, qv);
                    QObject::connect(watcher, &QFileSystemWatcher::fileChanged, qv, [qv, watcher, qmlPath](const QString&) {
                        if (!watcher->files().contains(qmlPath) && QFileInfo::exists(qmlPath)) watcher->addPath(qmlPath);
                        QUrl u = QUrl::fromLocalFile(QFileInfo(qmlPath).absoluteFilePath());
                        qv->setSource(QUrl());
                        qv->engine()->clearComponentCache();
                        qv->setSource(u);
                    });
                    g_host->assign_out(out, hx_bool(true));
                } else {
                    g_host->assign_out(out, hx_bool(false));
                }
                return 1;
            }
        }
        if (qqw && m == "est_pret") {
            g_host->assign_out(out, hx_bool(qqw->status() == QQuickWidget::Ready));
            return 1;
        }
        if (qqw && m == "recharger") {
            QUrl srcUrl = qqw->source();
            if (!srcUrl.isEmpty()) {
                qqw->setSource(QUrl());
                qqw->engine()->clearComponentCache();
                qqw->setSource(srcUrl);
            }
            g_host->assign_out(out, hx_bool(qqw->status() == QQuickWidget::Ready));
            return 1;
        }
    }

    // --- QMenu / QMenuBar Methods ---
    if (auto* mb = qobject_cast<QMenuBar*>(wb->obj.data())) {
        if (m == "ajouter_menu") {
            QMenu* sub = mb->addMenu(argQStr(args, argc, 0, "titre", "Menu"));
            g_host->assign_out(out, wrapWidget(sub, "menu", false));
            return 1;
        }
    }
    if (auto* menu = qobject_cast<QMenu*>(wb->obj.data())) {
        if (m == "ajouter_action") {
            QString txt = argQStr(args, argc, 0, "texte", "Action");
            QAction* act = menu->addAction(txt);
            QString sc = argQStr(args, argc, 2, "raccourci");
            if (!sc.isEmpty()) act->setShortcut(QKeySequence(sc));
            HxVal fn = hx_nul();
            if (argVal(args, argc, 1, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(act, &QAction::triggered, act, [cb]() {
                    HxVal r = cb->invoke();
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "ajouter_separateur") { menu->addSeparator(); g_host->assign_out(out, hx_nul()); return 1; }
    }
    if (auto* tb = qobject_cast<QToolBar*>(wb->obj.data())) {
        if (m == "ajouter_action") {
            QString txt = argQStr(args, argc, 0, "texte", "Action");
            QAction* act = tb->addAction(txt);
            QString sc = argQStr(args, argc, 2, "raccourci");
            if (!sc.isEmpty()) act->setShortcut(QKeySequence(sc));
            HxVal fn = hx_nul();
            if (argVal(args, argc, 1, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(act, &QAction::triggered, act, [cb]() {
                    HxVal r = cb->invoke();
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "ajouter_separateur") { tb->addSeparator(); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "ajouter") {
            if (argc >= 1) {
                if (auto* childBox = extractWidgetBox(args[0])) {
                    if (auto* cw = qobject_cast<QWidget*>(childBox->obj.data())) {
                        tb->addWidget(cw);
                        childBox->owned = false;
                    }
                }
            }
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    if (!w) return 0;

    // --- 2D Canvas & Chart Widget Methods ---
    if (auto* cv = qobject_cast<HxCanvasWidget*>(w)) {
        if (dispatchCanvasMethod(cv, rt, m, args, argc, out)) return 1;
    }

    // --- Common Widget Lifecycle & Geometry ---
    if (m == "afficher") { w->show(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "cacher") { w->hide(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "fermer") { w->close(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "executer_modal") {
        if (auto* dlg = qobject_cast<QDialog*>(w)) {
            g_host->assign_out(out, hx_int(dlg->exec()));
            return 1;
        }
        w->show();
        g_host->assign_out(out, hx_int(0));
        return 1;
    }
    if (m == "definir_titre") { w->setWindowTitle(argQStr(args, argc, 0, "titre")); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "obtenir_titre") { g_host->assign_out(out, makeQStr(w->windowTitle())); return 1; }
    if (m == "redimensionner") {
        w->resize(static_cast<int>(argInt(args, argc, 0, "largeur", w->width())),
                  static_cast<int>(argInt(args, argc, 1, "hauteur", w->height())));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_taille_min") {
        w->setMinimumSize(static_cast<int>(argInt(args, argc, 0, "largeur", 0)),
                          static_cast<int>(argInt(args, argc, 1, "hauteur", 0)));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_taille_max") {
        w->setMaximumSize(static_cast<int>(argInt(args, argc, 0, "largeur", 16777215)),
                          static_cast<int>(argInt(args, argc, 1, "hauteur", 16777215)));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_taille_fixe") {
        int lw = static_cast<int>(argInt(args, argc, 0, "largeur", 0));
        int lh = static_cast<int>(argInt(args, argc, 1, "hauteur", 0));
        if (lw > 0) w->setFixedWidth(lw);
        if (lh > 0) w->setFixedHeight(lh);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_actif") { w->setEnabled(argBool(args, argc, 0, "actif", true)); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_visible") { w->setVisible(argBool(args, argc, 0, "visible", true)); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_infobulle") { w->setToolTip(argQStr(args, argc, 0, "texte")); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_style") { w->setStyleSheet(argQStr(args, argc, 0, "style")); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_theme") {
        HxVal tv = hx_nul();
        if (argVal(args, argc, 0, "theme", tv)) {
            if (tv.kind == HX_DICO) w->setStyleSheet(buildCustomThemeQSS(tv));
            else w->setStyleSheet(buildThemeQSS(valToStdStr(tv)));
            g_host->release(&tv);
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_police") {
        QFont f = w->font();
        QString fam = argQStr(args, argc, 0, "famille");
        if (!fam.isEmpty()) f.setFamily(fam);
        int sz = static_cast<int>(argInt(args, argc, 1, "taille", f.pointSize() > 0 ? f.pointSize() : 11));
        f.setPointSize(sz);
        if (argc >= 3 || argBool(args, argc, 2, "gras", false)) f.setBold(argBool(args, argc, 2, "gras", false));
        w->setFont(f);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_opacite") {
        double d = std::clamp(argNum(args, argc, 0, "opacite", 1.0), 0.0, 1.0);
        if (w->isWindow()) w->setWindowOpacity(d);
        else {
            auto* eff = qobject_cast<QGraphicsOpacityEffect*>(w->graphicsEffect());
            if (!eff) { eff = new QGraphicsOpacityEffect(w); w->setGraphicsEffect(eff); }
            eff->setOpacity(d);
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_ombre") {
        auto* sh = new QGraphicsDropShadowEffect(w);
        sh->setBlurRadius(argNum(args, argc, 0, "flou", 18.0));
        sh->setOffset(argNum(args, argc, 1, "x", 0.0), argNum(args, argc, 2, "y", 4.0));
        sh->setColor(QColor(argQStr(args, argc, 3, "couleur", "#66000000")));
        w->setGraphicsEffect(sh);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_coins") {
        int r = static_cast<int>(argInt(args, argc, 0, "rayon", 8));
        w->setStyleSheet(w->styleSheet() + QString("\nborder-radius: %1px;").arg(r));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_accessibilite") {
        w->setAccessibleName(argQStr(args, argc, 0, "nom"));
        w->setAccessibleDescription(argQStr(args, argc, 1, "description"));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "focus") { w->setFocus(); w->activateWindow(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "animer") {
        QAbstractAnimation* anim = createWidgetAnimation(w, rt, args, argc);
        g_host->assign_out(out, wrapAnim(anim));
        return 1;
    }
    if (m == "raccourci") {
        QString seq = argQStr(args, argc, 0, "touches");
        HxVal fn = hx_nul();
        if (argVal(args, argc, 1, "fonction", fn) && fn.kind == HX_FONCTION) {
            auto* sc = new QShortcut(QKeySequence(seq), w);
            auto cb = std::make_shared<HxCallback>(rt, fn);
            QObject::connect(sc, &QShortcut::activated, w, [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            });
        }
        g_host->release(&fn);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "activer_glisser_deposer") {
        w->setAcceptDrops(true);
        HxVal fn = hx_nul();
        if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
            getOrCreateFilter(w)->onDrop = std::make_shared<HxCallback>(rt, fn);
        }
        g_host->release(&fn);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "quand_ferme") {
        HxVal fn = hx_nul();
        if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
            getOrCreateFilter(w)->onClose = std::make_shared<HxCallback>(rt, fn);
        }
        g_host->release(&fn);
        g_host->assign_out(out, hx_nul());
        return 1;
    }

    // --- MainWindow helpers (menu bar, toolbar, status bar) ---
    if (auto* mw = qobject_cast<QMainWindow*>(w)) {
        if (m == "barre_menus") {
            g_host->assign_out(out, wrapWidget(mw->menuBar(), "barre_menus", false));
            return 1;
        }
        if (m == "ajouter_barre_outils") {
            QToolBar* tb = nullptr;
            if (argc >= 1 && args[0].kind == HX_HANDLE) {
                if (auto* cb = extractWidgetBox(args[0])) {
                    tb = qobject_cast<QToolBar*>(cb->obj.data());
                    if (tb) { mw->addToolBar(tb); cb->owned = false; }
                }
            }
            if (!tb) tb = mw->addToolBar(argQStr(args, argc, 0, "titre", "Outils"));
            g_host->assign_out(out, wrapWidget(tb, "barre_outils", false));
            return 1;
        }
        if (m == "definir_statut") {
            mw->statusBar()->showMessage(argQStr(args, argc, 0, "message"),
                                         static_cast<int>(argInt(args, argc, 1, "duree", 0)));
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    // --- Layout / Container Methods ---
    QLayout* lay = qobject_cast<QLayout*>(wb->layoutObj.data());
    if (!lay) lay = w->layout();

    if (m == "definir_marges") {
        if (lay) {
            int l = static_cast<int>(argInt(args, argc, 0, "gauche", 12));
            int t = static_cast<int>(argInt(args, argc, 1, "haut", l));
            int r = static_cast<int>(argInt(args, argc, 2, "droite", l));
            int b = static_cast<int>(argInt(args, argc, 3, "bas", t));
            lay->setContentsMargins(l, t, r, b);
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_espacement") {
        if (lay) lay->setSpacing(static_cast<int>(argInt(args, argc, 0, "espacement", 8)));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "ajouter_etirement") {
        if (auto* bl = qobject_cast<QBoxLayout*>(lay)) {
            bl->addStretch(static_cast<int>(argInt(args, argc, 0, "facteur", 1)));
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "ajouter_grille") {
        if (auto* gl = qobject_cast<QGridLayout*>(lay)) {
            HxVal cv = hx_nul();
            if (argVal(args, argc, 0, "composant", cv)) {
                if (auto* cb = extractWidgetBox(cv)) {
                    if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                        int row = static_cast<int>(argInt(args, argc, 1, "ligne", 0));
                        int col = static_cast<int>(argInt(args, argc, 2, "colonne", 0));
                        int rspan = static_cast<int>(argInt(args, argc, 3, "lignes", 1));
                        int cspan = static_cast<int>(argInt(args, argc, 4, "colonnes", 1));
                        gl->addWidget(cw, row, col, rspan, cspan);
                        cb->owned = false;
                    }
                }
                g_host->release(&cv);
            }
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "ajouter") {
        if (auto* sp = qobject_cast<QSplitter*>(w)) {
            if (argc >= 1) {
                if (auto* cb = extractWidgetBox(args[0])) {
                    if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                        sp->addWidget(cw);
                        cb->owned = false;
                    }
                }
            }
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (auto* sa = qobject_cast<QScrollArea*>(w)) {
            if (argc >= 1) {
                if (auto* cb = extractWidgetBox(args[0])) {
                    if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                        sa->setWidget(cw);
                        sa->setWidgetResizable(true);
                        cb->owned = false;
                    }
                }
            }
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (auto* sw = qobject_cast<QStackedWidget*>(w)) {
            if (argc >= 1) {
                if (auto* cb = extractWidgetBox(args[0])) {
                    if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                        int idx = sw->addWidget(cw);
                        cb->owned = false;
                        g_host->assign_out(out, hx_int(idx));
                        return 1;
                    }
                }
            }
            g_host->assign_out(out, hx_int(-1));
            return 1;
        }
        if (lay && argc >= 1) {
            if (auto* cb = extractWidgetBox(args[0])) {
                if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                    if (auto* bl = qobject_cast<QBoxLayout*>(lay)) {
                        int stretch = static_cast<int>(argInt(args, argc, 1, "etirement", 0));
                        bl->addWidget(cw, stretch);
                    } else if (auto* gl = qobject_cast<QGridLayout*>(lay)) {
                        int row = static_cast<int>(argInt(args, argc, 1, "ligne", gl->rowCount()));
                        int col = static_cast<int>(argInt(args, argc, 2, "colonne", 0));
                        gl->addWidget(cw, row, col);
                    } else {
                        lay->addWidget(cw);
                    }
                    cb->owned = false;
                }
            }
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }

    // --- StackedWidget & TabWidget ---
    if (auto* sw = qobject_cast<QStackedWidget*>(w)) {
        if (m == "ajouter_page") {
            if (argc >= 1) {
                if (auto* cb = extractWidgetBox(args[0])) {
                    if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                        int idx = sw->addWidget(cw);
                        cb->owned = false;
                        g_host->assign_out(out, hx_int(idx));
                        return 1;
                    }
                }
            }
            g_host->assign_out(out, hx_int(-1));
            return 1;
        }
        if (m == "changer_page") {
            int idx = static_cast<int>(argInt(args, argc, 0, "indice", 0));
            if (idx >= 0 && idx < sw->count()) sw->setCurrentIndex(idx);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "page_courante") { g_host->assign_out(out, hx_int(sw->currentIndex())); return 1; }
    }

    if (auto* tw = qobject_cast<QTabWidget*>(w)) {
        if (m == "ajouter_onglet") {
            QString titre = argQStr(args, argc, 0, "titre", "Onglet");
            HxVal cv = hx_nul();
            int idx = -1;
            if (argVal(args, argc, 1, "contenu", cv)) {
                if (auto* cb = extractWidgetBox(cv)) {
                    if (auto* cw = qobject_cast<QWidget*>(cb->obj.data())) {
                        idx = tw->addTab(cw, titre);
                        cb->owned = false;
                    }
                }
                g_host->release(&cv);
            }
            g_host->assign_out(out, hx_int(idx));
            return 1;
        }
        if (m == "fermer_onglet") {
            int idx = static_cast<int>(argInt(args, argc, 0, "indice", tw->currentIndex()));
            if (idx >= 0 && idx < tw->count()) tw->removeTab(idx);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "onglet_courant") { g_host->assign_out(out, hx_int(tw->currentIndex())); return 1; }
        if (m == "definir_onglet") { tw->setCurrentIndex(static_cast<int>(argInt(args, argc, 0, "indice", 0))); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "definir_titre_onglet") {
            int idx = static_cast<int>(argInt(args, argc, 0, "indice", tw->currentIndex()));
            tw->setTabText(idx, argQStr(args, argc, 1, "titre"));
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "nombre_onglets") { g_host->assign_out(out, hx_int(tw->count())); return 1; }
        if (m == "quand_change") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(tw, &QTabWidget::currentChanged, tw, [cb](int idx) {
                    HxVal a = hx_int(idx);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    // --- Text / Value Getters & Setters ---
    if (m == "definir_texte") {
        QString s = argQStr(args, argc, 0, "texte");
        if (auto* l = qobject_cast<QLabel*>(w)) l->setText(s);
        else if (auto* b = qobject_cast<QAbstractButton*>(w)) b->setText(s);
        else if (auto* le = qobject_cast<QLineEdit*>(w)) le->setText(s);
        else if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) pe->setPlainText(s);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "obtenir_texte") {
        if (auto* l = qobject_cast<QLabel*>(w)) g_host->assign_out(out, makeQStr(l->text()));
        else if (auto* b = qobject_cast<QAbstractButton*>(w)) g_host->assign_out(out, makeQStr(b->text()));
        else if (auto* le = qobject_cast<QLineEdit*>(w)) g_host->assign_out(out, makeQStr(le->text()));
        else if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) g_host->assign_out(out, makeQStr(pe->toPlainText()));
        else if (auto* cm = qobject_cast<QComboBox*>(w)) g_host->assign_out(out, makeQStr(cm->currentText()));
        else g_host->assign_out(out, makeStr(""));
        return 1;
    }
    if (m == "definir_placeholder") {
        QString s = argQStr(args, argc, 0, "texte");
        if (auto* le = qobject_cast<QLineEdit*>(w)) le->setPlaceholderText(s);
        else if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) pe->setPlaceholderText(s);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_alignement") {
        std::string al = argStr(args, argc, 0, "alignement", "gauche");
        Qt::Alignment flag = Qt::AlignLeft | Qt::AlignVCenter;
        if (al == "centre" || al == "center") flag = Qt::AlignCenter;
        else if (al == "droite" || al == "right") flag = Qt::AlignRight | Qt::AlignVCenter;
        if (auto* l = qobject_cast<QLabel*>(w)) l->setAlignment(flag);
        else if (auto* le = qobject_cast<QLineEdit*>(w)) le->setAlignment(flag);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_valeur") {
        if (auto* b = qobject_cast<QAbstractButton*>(w)) b->setChecked(argBool(args, argc, 0, "valeur", false));
        else if (auto* pb = qobject_cast<QProgressBar*>(w)) pb->setValue(static_cast<int>(argInt(args, argc, 0, "valeur", 0)));
        else if (auto* sl = qobject_cast<QSlider*>(w)) sl->setValue(static_cast<int>(argInt(args, argc, 0, "valeur", 0)));
        else if (auto* sp = qobject_cast<QSpinBox*>(w)) sp->setValue(static_cast<int>(argInt(args, argc, 0, "valeur", 0)));
        else if (auto* de = qobject_cast<QDateEdit*>(w)) de->setDate(QDate::fromString(argQStr(args, argc, 0, "valeur"), Qt::ISODate));
        else if (auto* le = qobject_cast<QLineEdit*>(w)) le->setText(argQStr(args, argc, 0, "valeur"));
        else if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) pe->setPlainText(argQStr(args, argc, 0, "valeur"));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "obtenir_valeur") {
        if (auto* b = qobject_cast<QAbstractButton*>(w)) g_host->assign_out(out, hx_bool(b->isChecked()));
        else if (auto* pb = qobject_cast<QProgressBar*>(w)) g_host->assign_out(out, hx_int(pb->value()));
        else if (auto* sl = qobject_cast<QSlider*>(w)) g_host->assign_out(out, hx_int(sl->value()));
        else if (auto* sp = qobject_cast<QSpinBox*>(w)) g_host->assign_out(out, hx_int(sp->value()));
        else if (auto* de = qobject_cast<QDateEdit*>(w)) g_host->assign_out(out, makeQStr(de->date().toString(Qt::ISODate)));
        else if (auto* le = qobject_cast<QLineEdit*>(w)) g_host->assign_out(out, makeQStr(le->text()));
        else if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) g_host->assign_out(out, makeQStr(pe->toPlainText()));
        else if (auto* cm = qobject_cast<QComboBox*>(w)) g_host->assign_out(out, makeQStr(cm->currentText()));
        else g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "definir_image") {
        if (auto* l = qobject_cast<QLabel*>(w)) {
            QString path = argQStr(args, argc, 0, "chemin");
            QPixmap pm(path);
            int lw = static_cast<int>(argInt(args, argc, 1, "largeur", 0));
            int lh = static_cast<int>(argInt(args, argc, 2, "hauteur", 0));
            if (lw > 0 && lh > 0) pm = pm.scaled(lw, lh, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            l->setPixmap(pm);
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }

    // --- Button Events & Programmatic Click ---
    if (auto* btn = qobject_cast<QAbstractButton*>(w)) {
        if (m == "quand_clique") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(btn, &QAbstractButton::clicked, btn, [cb]() {
                    HxVal r = cb->invoke();
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "quand_change") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(btn, &QAbstractButton::toggled, btn, [cb](bool checked) {
                    HxVal a = hx_bool(checked);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "cliquer") { btn->click(); g_host->assign_out(out, hx_nul()); return 1; }
    }

    // --- LineEdit & PlainTextEdit Events ---
    if (auto* le = qobject_cast<QLineEdit*>(w)) {
        if (m == "quand_change") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(le, &QLineEdit::textChanged, le, [cb](const QString& t) {
                    HxVal a = makeQStr(t);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "quand_valide") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(le, &QLineEdit::returnPressed, le, [cb, le]() {
                    HxVal a = makeQStr(le->text());
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "definir_mot_de_passe") {
            le->setEchoMode(argBool(args, argc, 0, "actif", true) ? QLineEdit::Password : QLineEdit::Normal);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "definir_lecture_seule") {
            le->setReadOnly(argBool(args, argc, 0, "actif", true));
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }
    if (auto* pe = qobject_cast<QPlainTextEdit*>(w)) {
        if (m == "quand_change") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(pe, &QPlainTextEdit::textChanged, pe, [cb, pe]() {
                    HxVal a = makeQStr(pe->toPlainText());
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "chercher") {
            bool found = pe->find(argQStr(args, argc, 0, "texte"));
            g_host->assign_out(out, hx_bool(found));
            return 1;
        }
        if (m == "ajouter_ligne") { pe->appendPlainText(argQStr(args, argc, 0, "texte")); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "vider") { pe->clear(); g_host->assign_out(out, hx_nul()); return 1; }
    }

    // --- Slider / SpinBox / DateEdit Events ---
    if (auto* sl = qobject_cast<QSlider*>(w)) {
        if (m == "quand_change") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(sl, &QSlider::valueChanged, sl, [cb](int v) {
                    HxVal a = hx_int(v);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "definir_plage") {
            sl->setRange(static_cast<int>(argInt(args, argc, 0, "min", 0)),
                         static_cast<int>(argInt(args, argc, 1, "max", 100)));
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }
    if (auto* sp = qobject_cast<QSpinBox*>(w)) {
        if (m == "quand_change") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(sp, QOverload<int>::of(&QSpinBox::valueChanged), sp, [cb](int v) {
                    HxVal a = hx_int(v);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    // --- ComboBox ---
    if (auto* cm = qobject_cast<QComboBox*>(w)) {
        if (m == "ajouter_element") { cm->addItem(argQStr(args, argc, 0, "texte")); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "definir_elements") {
            cm->clear();
            HxVal lv = hx_nul();
            if (argVal(args, argc, 0, "elements", lv) && lv.kind == HX_LISTE) {
                int64_t n = g_host->list_len(&lv);
                for (int64_t i = 0; i < n; ++i) {
                    HxVal it = hx_nul();
                    if (g_host->list_get(&lv, i, &it)) { cm->addItem(valToQStr(it)); g_host->release(&it); }
                }
            }
            g_host->release(&lv);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "selection") { g_host->assign_out(out, makeQStr(cm->currentText())); return 1; }
        if (m == "indice_selection") { g_host->assign_out(out, hx_int(cm->currentIndex())); return 1; }
        if (m == "definir_selection") { cm->setCurrentIndex(static_cast<int>(argInt(args, argc, 0, "indice", 0))); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "vider") { cm->clear(); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "quand_change" || m == "quand_selectionne") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(cm, &QComboBox::currentTextChanged, cm, [cb](const QString& t) {
                    HxVal a = makeQStr(t);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    // --- ListWidget ---
    if (auto* lw = qobject_cast<QListWidget*>(w)) {
        if (m == "ajouter_element") { lw->addItem(argQStr(args, argc, 0, "texte")); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "definir_elements") {
            lw->clear();
            HxVal lv = hx_nul();
            if (argVal(args, argc, 0, "elements", lv) && lv.kind == HX_LISTE) {
                int64_t n = g_host->list_len(&lv);
                for (int64_t i = 0; i < n; ++i) {
                    HxVal it = hx_nul();
                    if (g_host->list_get(&lv, i, &it)) { lw->addItem(valToQStr(it)); g_host->release(&it); }
                }
            }
            g_host->release(&lv);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "vider") { lw->clear(); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "nombre_elements") { g_host->assign_out(out, hx_int(lw->count())); return 1; }
        if (m == "selection") {
            auto* cur = lw->currentItem();
            g_host->assign_out(out, cur ? makeQStr(cur->text()) : makeStr(""));
            return 1;
        }
        if (m == "indice_selection") { g_host->assign_out(out, hx_int(lw->currentRow())); return 1; }
        if (m == "definir_selection") { lw->setCurrentRow(static_cast<int>(argInt(args, argc, 0, "indice", 0))); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "quand_selectionne") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(lw, &QListWidget::currentTextChanged, lw, [cb](const QString& t) {
                    HxVal a = makeQStr(t);
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "quand_double_clique") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(lw, &QListWidget::itemDoubleClicked, lw, [cb](QListWidgetItem* it) {
                    if (!it) return;
                    HxVal a = makeQStr(it->text());
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    // --- TableWidget ---
    if (auto* tbl = qobject_cast<QTableWidget*>(w)) {
        if (m == "definir_colonnes") {
            HxVal lv = hx_nul();
            if (argVal(args, argc, 0, "colonnes", lv) && lv.kind == HX_LISTE) {
                int64_t n = g_host->list_len(&lv);
                tbl->setColumnCount(static_cast<int>(n));
                QStringList hdrs;
                for (int64_t i = 0; i < n; ++i) {
                    HxVal it = hx_nul();
                    if (g_host->list_get(&lv, i, &it)) { hdrs << valToQStr(it); g_host->release(&it); }
                }
                tbl->setHorizontalHeaderLabels(hdrs);
                tbl->horizontalHeader()->setStretchLastSection(true);
            }
            g_host->release(&lv);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "ajouter_ligne") {
            int r = tbl->rowCount();
            tbl->insertRow(r);
            HxVal lv = hx_nul();
            if (argVal(args, argc, 0, "valeurs", lv) && lv.kind == HX_LISTE) {
                int64_t n = g_host->list_len(&lv);
                if (n > tbl->columnCount()) tbl->setColumnCount(static_cast<int>(n));
                for (int64_t c = 0; c < n; ++c) {
                    HxVal it = hx_nul();
                    if (g_host->list_get(&lv, c, &it)) {
                        tbl->setItem(r, static_cast<int>(c), new QTableWidgetItem(valToQStr(it)));
                        g_host->release(&it);
                    }
                }
            }
            g_host->release(&lv);
            g_host->assign_out(out, hx_int(r));
            return 1;
        }
        if (m == "definir_cellule") {
            int r = static_cast<int>(argInt(args, argc, 0, "ligne", 0));
            int c = static_cast<int>(argInt(args, argc, 1, "colonne", 0));
            QString txt = argQStr(args, argc, 2, "texte");
            if (r >= tbl->rowCount()) tbl->setRowCount(r + 1);
            if (c >= tbl->columnCount()) tbl->setColumnCount(c + 1);
            tbl->setItem(r, c, new QTableWidgetItem(txt));
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "obtenir_cellule") {
            int r = static_cast<int>(argInt(args, argc, 0, "ligne", 0));
            int c = static_cast<int>(argInt(args, argc, 1, "colonne", 0));
            auto* it = tbl->item(r, c);
            g_host->assign_out(out, it ? makeQStr(it->text()) : makeStr(""));
            return 1;
        }
        if (m == "vider") { tbl->setRowCount(0); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "nombre_lignes") { g_host->assign_out(out, hx_int(tbl->rowCount())); return 1; }
        if (m == "ligne_selectionnee") { g_host->assign_out(out, hx_int(tbl->currentRow())); return 1; }
        if (m == "selectionner_ligne") { tbl->selectRow(static_cast<int>(argInt(args, argc, 0, "ligne", 0))); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "quand_selectionne") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(tbl, &QTableWidget::cellClicked, tbl, [cb](int row, int col) {
                    HxVal a[2] = { hx_int(row), hx_int(col) };
                    HxVal r = cb->invoke(a, 2);
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "quand_double_clique") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(tbl, &QTableWidget::cellDoubleClicked, tbl, [cb](int row, int col) {
                    HxVal a[2] = { hx_int(row), hx_int(col) };
                    HxVal r = cb->invoke(a, 2);
                    if (g_host) g_host->release(&r);
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    // --- TreeWidget ---
    if (auto* tr = qobject_cast<QTreeWidget*>(w)) {
        if (m == "definir_entete") { tr->setHeaderLabel(argQStr(args, argc, 0, "titre")); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "ajouter_noeud") {
            QString txt = argQStr(args, argc, 0, "texte");
            QString parentTxt = argQStr(args, argc, 1, "parent");
            auto* item = new QTreeWidgetItem(QStringList{txt});
            if (!parentTxt.isEmpty()) {
                auto found = tr->findItems(parentTxt, Qt::MatchExactly | Qt::MatchRecursive, 0);
                if (!found.isEmpty()) found.first()->addChild(item);
                else tr->addTopLevelItem(item);
            } else {
                tr->addTopLevelItem(item);
            }
            g_host->assign_out(out, hx_nul());
            return 1;
        }
        if (m == "vider") { tr->clear(); g_host->assign_out(out, hx_nul()); return 1; }
        if (m == "selection") {
            auto* it = tr->currentItem();
            g_host->assign_out(out, it ? makeQStr(it->text(0)) : makeStr(""));
            return 1;
        }
        if (m == "quand_selectionne") {
            HxVal fn = hx_nul();
            if (argVal(args, argc, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
                auto cb = std::make_shared<HxCallback>(rt, fn);
                QObject::connect(tr, &QTreeWidget::itemClicked, tr, [cb](QTreeWidgetItem* it, int) {
                    if (!it) return;
                    HxVal a = makeQStr(it->text(0));
                    HxVal r = cb->invoke(&a, 1);
                    if (g_host) { g_host->release(&a); g_host->release(&r); }
                });
            }
            g_host->release(&fn);
            g_host->assign_out(out, hx_nul());
            return 1;
        }
    }

    return 0;
}

HxVal wrapWidget(QObject* obj, const std::string& role, bool owned,
                 QObject* layoutObj, QWidget* contentWidget) {
    auto* wb = new WidgetBox{obj, role, owned, layoutObj, contentWidget};
    HxVal out = hx_nul();
    g_host->make_handle("QtWidget", wb, widgetDestroy, widgetMethod, widgetAttrGet, widgetAttrSet, &out);
    return out;
}

// ============================================================================
// Helper: QML Source Loader (accepts file path OR inline QML code string)
// ============================================================================

static QUrl resolveQmlSourceUrl(const QString& srcOrPath, QObject* owner) {
    if (QFileInfo::exists(srcOrPath)) {
        return QUrl::fromLocalFile(QFileInfo(srcOrPath).absoluteFilePath());
    }
    // Inline QML text -> write to auto-cleaned QTemporaryFile owned by view/widget
    auto* tmp = new QTemporaryFile(owner);
    tmp->setFileTemplate(QDir::tempPath() + "/hexal_qml_XXXXXX.qml");
    if (tmp->open()) {
        tmp->write(srcOrPath.toUtf8());
        tmp->flush();
        return QUrl::fromLocalFile(tmp->fileName());
    }
    return QUrl();
}

// ============================================================================
// Module: `interface` (Qt 6 Widgets + Layouts + Themes + Animations + Qt Quick)
// ============================================================================

void buildModInterface(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("interface", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) {
        g_host->module_add_fn(outMod, name, fn);
    };

    reg("version_qt", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        g_host->assign_out(out, makeStr(qVersion()));
    });

    reg("creer_fenetre", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString titre = argQStr(a, n, 0, "titre", "Application HEXAL");
        int w = static_cast<int>(argInt(a, n, 1, "largeur", 960));
        int h = static_cast<int>(argInt(a, n, 2, "hauteur", 640));
        std::string theme = argStr(a, n, 3, "theme", "");
        QString icone = argQStr(a, n, -1, "icone");
        bool resizable = argBool(a, n, -1, "redimensionnable", true);

        auto* mw = new QMainWindow();
        mw->setWindowTitle(titre);
        mw->resize(w, h);
        if (!resizable) mw->setFixedSize(w, h);
        if (!icone.isEmpty() && QFileInfo::exists(icone)) mw->setWindowIcon(QIcon(icone));

        auto* central = new QWidget(mw);
        auto* rootLay = new QVBoxLayout(central);
        rootLay->setContentsMargins(16, 16, 16, 16);
        rootLay->setSpacing(10);
        mw->setCentralWidget(central);

        if (!theme.empty()) {
            ensureQtApp()->setStyleSheet(buildThemeQSS(theme));
        }
        mw->show();
        g_host->assign_out(out, wrapWidget(mw, "fenetre", true, rootLay, central));
    });

    reg("creer_fenetre_secondaire", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString titre = argQStr(a, n, 0, "titre", "Dialogue HEXAL");
        int w = static_cast<int>(argInt(a, n, 1, "largeur", 480));
        int h = static_cast<int>(argInt(a, n, 2, "hauteur", 320));
        bool modal = argBool(a, n, 3, "modal", true);
        QWidget* parentW = nullptr;
        HxVal pv = hx_nul();
        if (argVal(a, n, -1, "parent", pv)) { parentW = extractWidget(pv); g_host->release(&pv); }

        auto* dlg = new QDialog(parentW);
        dlg->setWindowTitle(titre);
        dlg->resize(w, h);
        dlg->setModal(modal);
        auto* lay = new QVBoxLayout(dlg);
        lay->setContentsMargins(16, 16, 16, 16);
        lay->setSpacing(10);
        g_host->assign_out(out, wrapWidget(dlg, "fenetre_secondaire", parentW == nullptr, lay, dlg));
    });

    reg("lancer", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto* app = ensureQtApp();
        int code = app->exec();
        g_host->assign_out(out, hx_int(code));
    });

    reg("quitter", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        int code = static_cast<int>(argInt(a, n, 0, "code", 0));
        if (auto* app = QCoreApplication::instance()) {
            app->exit(code);
        }
        g_host->assign_out(out, hx_nul());
    });

    reg("traiter_evenements", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        if (auto* app = QCoreApplication::instance()) app->processEvents();
        g_host->assign_out(out, hx_nul());
    });

    // Thread-safe dispatch from ANY background worker thread onto Qt GUI main thread!
    reg("executer_sur_ui", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = QCoreApplication::instance();
        if (!app) app = ensureQtApp();
        HxVal fn = hx_nul();
        if (argVal(a, n, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCallback>(g_rt ? g_rt : rt, fn);
            QMetaObject::invokeMethod(app, [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            }, Qt::QueuedConnection);
        }
        g_host->release(&fn);
        g_host->assign_out(out, hx_nul());
    });

    reg("minuteur", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = ensureQtApp();
        int ms = static_cast<int>(argInt(a, n, 0, "intervalle", 1000));
        bool single = argBool(a, n, 2, "unique", false);
        auto* timer = new QTimer(app);
        timer->setSingleShot(single);
        HxVal fn = hx_nul();
        if (argVal(a, n, 1, "fonction", fn) && fn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCallback>(rt, fn);
            QObject::connect(timer, &QTimer::timeout, timer, [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            });
        }
        g_host->release(&fn);
        timer->start(ms);
        auto* tb = new TimerBox{timer};
        HxVal h = hx_nul();
        g_host->make_handle("Minuteur", tb, timerDestroy, timerMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h);
    });

    reg("differe", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = ensureQtApp();
        int ms = static_cast<int>(argInt(a, n, 0, "delai", 0));
        HxVal fn = hx_nul();
        if (argVal(a, n, 1, "fonction", fn) && fn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCallback>(rt, fn);
            QTimer::singleShot(ms, app, [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            });
        }
        g_host->release(&fn);
        g_host->assign_out(out, hx_nul());
    });

    reg("definir_theme", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = ensureQtApp();
        HxVal tv = hx_nul();
        if (argVal(a, n, 0, "theme", tv)) {
            if (tv.kind == HX_DICO) app->setStyleSheet(buildCustomThemeQSS(tv));
            else app->setStyleSheet(buildThemeQSS(valToStdStr(tv)));
            g_host->release(&tv);
        }
        g_host->assign_out(out, hx_nul());
    });

    reg("definir_style", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp()->setStyleSheet(argQStr(a, n, 0, "style"));
        g_host->assign_out(out, hx_nul());
    });

    reg("surveiller_style", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        QApplication* app = ensureQtApp();
        QString qssPath = argQStr(a, n, 0, "chemin");
        auto loadQss = [app, qssPath]() -> bool {
            QFile f(qssPath);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
            app->setStyleSheet(QString::fromUtf8(f.readAll()));
            return true;
        };
        if (qssPath.isEmpty() || !loadQss()) {
            g_host->assign_out(out, hx_bool(false));
            return;
        }
        auto* watcher = new QFileSystemWatcher(QStringList{qssPath}, app);
        QObject::connect(watcher, &QFileSystemWatcher::fileChanged, app, [watcher, qssPath, loadQss](const QString&) {
            if (!watcher->files().contains(qssPath) && QFileInfo::exists(qssPath)) watcher->addPath(qssPath);
            loadQss();
        });
        g_host->assign_out(out, hx_bool(true));
    });

    // --- Core Widgets ---
    reg("texte", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* l = new QLabel(argQStr(a, n, 0, "texte"));
        l->setWordWrap(argBool(a, n, -1, "retour_ligne", true));
        int sz = static_cast<int>(argInt(a, n, -1, "taille", 0));
        bool bold = argBool(a, n, -1, "gras", false);
        if (sz > 0 || bold) {
            QFont f = l->font();
            if (sz > 0) f.setPointSize(sz);
            if (bold) f.setBold(true);
            l->setFont(f);
        }
        QString col = argQStr(a, n, -1, "couleur");
        if (!col.isEmpty()) l->setStyleSheet(QString("color: %1; background: transparent;").arg(col));
        else l->setStyleSheet("background: transparent;");
        g_host->assign_out(out, wrapWidget(l, "texte"));
    });

    reg("bouton", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* b = new QPushButton(argQStr(a, n, 0, "texte", "Bouton"));
        QString ic = argQStr(a, n, -1, "icone");
        if (!ic.isEmpty() && QFileInfo::exists(ic)) b->setIcon(QIcon(ic));
        QString st = argQStr(a, n, -1, "style");
        if (!st.isEmpty()) b->setStyleSheet(st);
        HxVal fn = hx_nul();
        if (argVal(a, n, 1, "quand_clique", fn) && fn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCallback>(rt, fn);
            QObject::connect(b, &QPushButton::clicked, b, [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            });
        }
        g_host->release(&fn);
        g_host->assign_out(out, wrapWidget(b, "bouton"));
    });

    reg("champ_texte", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* le = new QLineEdit(argQStr(a, n, 0, "texte"));
        QString ph = argQStr(a, n, 1, "placeholder");
        if (!ph.isEmpty()) le->setPlaceholderText(ph);
        if (argBool(a, n, -1, "mot_de_passe", false)) le->setEchoMode(QLineEdit::Password);
        if (argBool(a, n, -1, "lecture_seule", false)) le->setReadOnly(true);
        g_host->assign_out(out, wrapWidget(le, "champ_texte"));
    });

    reg("zone_texte", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* pe = new QPlainTextEdit(argQStr(a, n, 0, "texte"));
        QString ph = argQStr(a, n, 1, "placeholder");
        if (!ph.isEmpty()) pe->setPlaceholderText(ph);
        if (argBool(a, n, -1, "lecture_seule", false)) pe->setReadOnly(true);
        g_host->assign_out(out, wrapWidget(pe, "zone_texte"));
    });

    reg("case_a_cocher", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* cb = new QCheckBox(argQStr(a, n, 0, "texte"));
        cb->setChecked(argBool(a, n, 1, "coche", false));
        g_host->assign_out(out, wrapWidget(cb, "case_a_cocher"));
    });

    reg("bouton_radio", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* rb = new QRadioButton(argQStr(a, n, 0, "texte"));
        rb->setChecked(argBool(a, n, 1, "coche", false));
        g_host->assign_out(out, wrapWidget(rb, "bouton_radio"));
    });

    reg("liste_deroulante", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* cm = new QComboBox();
        HxVal lv = hx_nul();
        if (argVal(a, n, 0, "elements", lv) && lv.kind == HX_LISTE) {
            int64_t cnt = g_host->list_len(&lv);
            for (int64_t i = 0; i < cnt; ++i) {
                HxVal it = hx_nul();
                if (g_host->list_get(&lv, i, &it)) { cm->addItem(valToQStr(it)); g_host->release(&it); }
            }
        }
        g_host->release(&lv);
        g_host->assign_out(out, wrapWidget(cm, "liste_deroulante"));
    });

    reg("onglets", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* tw = new QTabWidget();
        tw->setTabsClosable(argBool(a, n, 0, "fermables", false));
        g_host->assign_out(out, wrapWidget(tw, "onglets"));
    });

    reg("barre_outils", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* tb = new QToolBar(argQStr(a, n, 0, "titre", "Outils"));
        tb->setMovable(false);
        g_host->assign_out(out, wrapWidget(tb, "barre_outils"));
    });

    reg("barre_menus", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        if (n >= 1) {
            if (auto* mw = qobject_cast<QMainWindow*>(extractWidget(a[0]))) {
                g_host->assign_out(out, wrapWidget(mw->menuBar(), "barre_menus", false));
                return;
            }
        }
        g_host->assign_out(out, wrapWidget(new QMenuBar(), "barre_menus"));
    });

    reg("menu", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        g_host->assign_out(out, wrapWidget(new QMenu(argQStr(a, n, 0, "titre", "Menu")), "menu"));
    });

    reg("tableau", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* tbl = new QTableWidget();
        tbl->setAlternatingRowColors(true);
        tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->verticalHeader()->setVisible(false);
        HxVal cols = hx_nul();
        if (argVal(a, n, 0, "colonnes", cols) && cols.kind == HX_LISTE) {
            int64_t cnt = g_host->list_len(&cols);
            tbl->setColumnCount(static_cast<int>(cnt));
            QStringList hdrs;
            for (int64_t i = 0; i < cnt; ++i) {
                HxVal it = hx_nul();
                if (g_host->list_get(&cols, i, &it)) { hdrs << valToQStr(it); g_host->release(&it); }
            }
            tbl->setHorizontalHeaderLabels(hdrs);
            tbl->horizontalHeader()->setStretchLastSection(true);
        }
        g_host->release(&cols);
        g_host->assign_out(out, wrapWidget(tbl, "tableau"));
    });

    reg("liste", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* lw = new QListWidget();
        HxVal lv = hx_nul();
        if (argVal(a, n, 0, "elements", lv) && lv.kind == HX_LISTE) {
            int64_t cnt = g_host->list_len(&lv);
            for (int64_t i = 0; i < cnt; ++i) {
                HxVal it = hx_nul();
                if (g_host->list_get(&lv, i, &it)) { lw->addItem(valToQStr(it)); g_host->release(&it); }
            }
        }
        g_host->release(&lv);
        g_host->assign_out(out, wrapWidget(lw, "liste"));
    });

    reg("arborescence", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* tr = new QTreeWidget();
        tr->setHeaderLabel(argQStr(a, n, 0, "titre", "Éléments"));
        g_host->assign_out(out, wrapWidget(tr, "arborescence"));
    });

    reg("image", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* l = new QLabel();
        QString path = argQStr(a, n, 0, "chemin");
        if (!path.isEmpty() && QFileInfo::exists(path)) {
            QPixmap pm(path);
            int lw = static_cast<int>(argInt(a, n, 1, "largeur", 0));
            int lh = static_cast<int>(argInt(a, n, 2, "hauteur", 0));
            if (lw > 0 && lh > 0) pm = pm.scaled(lw, lh, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            l->setPixmap(pm);
        }
        l->setAlignment(Qt::AlignCenter);
        g_host->assign_out(out, wrapWidget(l, "image"));
    });

    reg("separateur", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* f = new QFrame();
        std::string ori = argStr(a, n, 0, "orientation", "horizontal");
        f->setFrameShape(ori == "vertical" ? QFrame::VLine : QFrame::HLine);
        f->setFrameShadow(QFrame::Sunken);
        g_host->assign_out(out, wrapWidget(f, "separateur"));
    });

    reg("barre_progression", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* pb = new QProgressBar();
        pb->setRange(static_cast<int>(argInt(a, n, 1, "min", 0)),
                     static_cast<int>(argInt(a, n, 2, "max", 100)));
        pb->setValue(static_cast<int>(argInt(a, n, 0, "valeur", 0)));
        g_host->assign_out(out, wrapWidget(pb, "barre_progression"));
    });

    auto makeSlider = [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        std::string ori = argStr(a, n, 3, "orientation", "horizontal");
        auto* sl = new QSlider(ori == "vertical" ? Qt::Vertical : Qt::Horizontal);
        sl->setRange(static_cast<int>(argInt(a, n, 0, "min", 0)),
                     static_cast<int>(argInt(a, n, 1, "max", 100)));
        sl->setValue(static_cast<int>(argInt(a, n, 2, "valeur", 50)));
        g_host->assign_out(out, wrapWidget(sl, "slider"));
    };
    reg("slider", makeSlider);
    reg("curseur", makeSlider);

    reg("selecteur_date", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* de = new QDateEdit(QDate::currentDate());
        de->setCalendarPopup(true);
        QString init = argQStr(a, n, 0, "date");
        if (!init.isEmpty()) de->setDate(QDate::fromString(init, Qt::ISODate));
        g_host->assign_out(out, wrapWidget(de, "selecteur_date"));
    });

    reg("compteur", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* sp = new QSpinBox();
        sp->setRange(static_cast<int>(argInt(a, n, 0, "min", 0)),
                     static_cast<int>(argInt(a, n, 1, "max", 1000)));
        sp->setValue(static_cast<int>(argInt(a, n, 2, "valeur", 0)));
        g_host->assign_out(out, wrapWidget(sp, "compteur"));
    });

    // --- Layouts & Containers ---
    auto makeCol = [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* box = new QWidget();
        auto* lay = new QVBoxLayout(box);
        lay->setSpacing(static_cast<int>(argInt(a, n, 0, "espacement", 8)));
        int m = static_cast<int>(argInt(a, n, 1, "marges", 0));
        lay->setContentsMargins(m, m, m, m);
        box->setStyleSheet("background: transparent;");
        g_host->assign_out(out, wrapWidget(box, "colonne", true, lay, box));
    };
    reg("colonne", makeCol);
    reg("layout_vertical", makeCol);

    auto makeRow = [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* box = new QWidget();
        auto* lay = new QHBoxLayout(box);
        lay->setSpacing(static_cast<int>(argInt(a, n, 0, "espacement", 8)));
        int m = static_cast<int>(argInt(a, n, 1, "marges", 0));
        lay->setContentsMargins(m, m, m, m);
        box->setStyleSheet("background: transparent;");
        g_host->assign_out(out, wrapWidget(box, "ligne", true, lay, box));
    };
    reg("ligne", makeRow);
    reg("layout_horizontal", makeRow);

    auto makeGrid = [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* box = new QWidget();
        auto* lay = new QGridLayout(box);
        lay->setSpacing(static_cast<int>(argInt(a, n, 0, "espacement", 8)));
        int m = static_cast<int>(argInt(a, n, 1, "marges", 0));
        lay->setContentsMargins(m, m, m, m);
        box->setStyleSheet("background: transparent;");
        g_host->assign_out(out, wrapWidget(box, "grille", true, lay, box));
    };
    reg("grille", makeGrid);
    reg("layout_grille", makeGrid);

    auto makePanel = [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* f = new QFrame();
        auto* lay = new QVBoxLayout(f);
        lay->setSpacing(static_cast<int>(argInt(a, n, 0, "espacement", 8)));
        int m = static_cast<int>(argInt(a, n, 1, "marges", 12));
        lay->setContentsMargins(m, m, m, m);
        g_host->assign_out(out, wrapWidget(f, "conteneur", true, lay, f));
    };
    reg("conteneur", makePanel);
    reg("panneau", makePanel);

    reg("carte", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* f = new QFrame();
        f->setObjectName("hx_carte");
        auto* lay = new QVBoxLayout(f);
        lay->setSpacing(static_cast<int>(argInt(a, n, 0, "espacement", 6)));
        int m = static_cast<int>(argInt(a, n, 1, "marges", 16));
        lay->setContentsMargins(m, m, m, m);
        QString titre = argQStr(a, n, -1, "titre");
        if (!titre.isEmpty()) {
            auto* tl = new QLabel(titre);
            QFont fn = tl->font(); fn.setBold(true); fn.setPointSize(11); tl->setFont(fn);
            tl->setStyleSheet("background: transparent;");
            lay->addWidget(tl);
        }
        g_host->assign_out(out, wrapWidget(f, "carte", true, lay, f));
    });

    reg("zone_defilement", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        auto* sa = new QScrollArea();
        sa->setWidgetResizable(true);
        sa->setFrameShape(QFrame::NoFrame);
        g_host->assign_out(out, wrapWidget(sa, "zone_defilement"));
    });

    reg("pile_vues", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        g_host->assign_out(out, wrapWidget(new QStackedWidget(), "pile_vues"));
    });

    reg("separateur_redimensionnable", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        std::string ori = argStr(a, n, 0, "orientation", "horizontal");
        auto* sp = new QSplitter(ori == "vertical" ? Qt::Vertical : Qt::Horizontal);
        g_host->assign_out(out, wrapWidget(sp, "separateur_redimensionnable"));
    });

    // --- Dialogs ---
    reg("dialogue_info", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QMessageBox::information(nullptr, argQStr(a, n, 0, "titre", "Information"), argQStr(a, n, 1, "message"));
        g_host->assign_out(out, hx_nul());
    });
    reg("dialogue_avertissement", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QMessageBox::warning(nullptr, argQStr(a, n, 0, "titre", "Avertissement"), argQStr(a, n, 1, "message"));
        g_host->assign_out(out, hx_nul());
    });
    reg("dialogue_erreur", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QMessageBox::critical(nullptr, argQStr(a, n, 0, "titre", "Erreur"), argQStr(a, n, 1, "message"));
        g_host->assign_out(out, hx_nul());
    });
    reg("dialogue_confirmation", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto r = QMessageBox::question(nullptr, argQStr(a, n, 0, "titre", "Confirmation"),
                                       argQStr(a, n, 1, "message"), QMessageBox::Yes | QMessageBox::No);
        g_host->assign_out(out, hx_bool(r == QMessageBox::Yes));
    });
    reg("dialogue_fichier_ouvrir", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString p = QFileDialog::getOpenFileName(nullptr, argQStr(a, n, 0, "titre", "Ouvrir un fichier"),
                                                 argQStr(a, n, 1, "dossier"), argQStr(a, n, 2, "filtre", "Tous (*.*)"));
        g_host->assign_out(out, makeQStr(p));
    });
    reg("dialogue_fichier_enregistrer", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString p = QFileDialog::getSaveFileName(nullptr, argQStr(a, n, 0, "titre", "Enregistrer"),
                                                 argQStr(a, n, 1, "dossier"), argQStr(a, n, 2, "filtre", "Tous (*.*)"));
        g_host->assign_out(out, makeQStr(p));
    });
    reg("dialogue_dossier", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString p = QFileDialog::getExistingDirectory(nullptr, argQStr(a, n, 0, "titre", "Choisir un dossier"),
                                                      argQStr(a, n, 1, "dossier"));
        g_host->assign_out(out, makeQStr(p));
    });
    reg("dialogue_texte", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        bool ok = false;
        QString s = QInputDialog::getText(nullptr, argQStr(a, n, 0, "titre", "Saisie"),
                                          argQStr(a, n, 1, "message", "Valeur :"),
                                          QLineEdit::Normal, argQStr(a, n, 2, "defaut"), &ok);
        g_host->assign_out(out, ok ? makeQStr(s) : makeStr(""));
    });

    // --- Animation Groups (Sequence & Parallel) ---
    auto makeAnimGroup = [](bool parallel, HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QAnimationGroup* grp = parallel ? static_cast<QAnimationGroup*>(new QParallelAnimationGroup())
                                        : static_cast<QAnimationGroup*>(new QSequentialAnimationGroup());
        HxVal lv = hx_nul();
        if (argVal(a, n, 0, "animations", lv) && lv.kind == HX_LISTE) {
            int64_t cnt = g_host->list_len(&lv);
            for (int64_t i = 0; i < cnt; ++i) {
                HxVal it = hx_nul();
                if (g_host->list_get(&lv, i, &it)) {
                    auto* ab = static_cast<AnimBox*>(g_host->get_handle_ptr(&it, "Animation"));
                    if (ab && ab->anim) {
                        ab->anim->stop();
                        grp->addAnimation(ab->anim.data());
                        ab->owned = false;
                    }
                    g_host->release(&it);
                }
            }
        }
        g_host->release(&lv);
        HxVal doneFn = hx_nul();
        if (argVal(a, n, -1, "quand_termine", doneFn) && doneFn.kind == HX_FONCTION) {
            auto cb = std::make_shared<HxCallback>(rt, doneFn);
            QObject::connect(grp, &QAbstractAnimation::finished, grp, [cb]() {
                HxVal r = cb->invoke();
                if (g_host) g_host->release(&r);
            });
        }
        g_host->release(&doneFn);
        if (argBool(a, n, -1, "auto_demarrer", true)) grp->start();
        g_host->assign_out(out, wrapAnim(grp));
    };
    reg("animer_sequence", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* grp = new QSequentialAnimationGroup();
        HxVal lv = hx_nul();
        if (argVal(a, n, 0, "animations", lv) && lv.kind == HX_LISTE) {
            int64_t cnt = g_host->list_len(&lv);
            for (int64_t i = 0; i < cnt; ++i) {
                HxVal it = hx_nul();
                if (g_host->list_get(&lv, i, &it)) {
                    auto* ab = static_cast<AnimBox*>(g_host->get_handle_ptr(&it, "Animation"));
                    if (ab && ab->anim) { ab->anim->stop(); grp->addAnimation(ab->anim.data()); ab->owned = false; }
                    g_host->release(&it);
                }
            }
        }
        g_host->release(&lv);
        if (argBool(a, n, -1, "auto_demarrer", true)) grp->start();
        g_host->assign_out(out, wrapAnim(grp));
        (void)rt;
    });
    reg("animer_parallele", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* grp = new QParallelAnimationGroup();
        HxVal lv = hx_nul();
        if (argVal(a, n, 0, "animations", lv) && lv.kind == HX_LISTE) {
            int64_t cnt = g_host->list_len(&lv);
            for (int64_t i = 0; i < cnt; ++i) {
                HxVal it = hx_nul();
                if (g_host->list_get(&lv, i, &it)) {
                    auto* ab = static_cast<AnimBox*>(g_host->get_handle_ptr(&it, "Animation"));
                    if (ab && ab->anim) { ab->anim->stop(); grp->addAnimation(ab->anim.data()); ab->owned = false; }
                    g_host->release(&it);
                }
            }
        }
        g_host->release(&lv);
        if (argBool(a, n, -1, "auto_demarrer", true)) grp->start();
        g_host->assign_out(out, wrapAnim(grp));
        (void)rt;
    });
    (void)makeAnimGroup;

    // --- Qt Quick / QML Integration ---
    reg("creer_vue_qml", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString src = argQStr(a, n, 0, "source");
        QString titre = argQStr(a, n, 1, "titre", "HEXAL Qt Quick");
        int w = static_cast<int>(argInt(a, n, 2, "largeur", 900));
        int h = static_cast<int>(argInt(a, n, 3, "hauteur", 600));

        auto* view = new QQuickView();
        if (const char* qp = std::getenv("QML_IMPORT_PATH"); qp && *qp) {
            view->engine()->setImportPathList(QStringList{QString::fromUtf8(qp)});
        } else if (const char* qp2 = std::getenv("QML2_IMPORT_PATH"); qp2 && *qp2) {
            view->engine()->setImportPathList(QStringList{QString::fromUtf8(qp2)});
        }
        view->setResizeMode(QQuickView::SizeRootObjectToView);
        view->setTitle(titre);
        view->resize(w, h);

        auto* bridge = new HexalQmlBridge(view);
        bridge->setObjectName("__hx_qml_bridge");
        view->rootContext()->setContextProperty("hexal", bridge);

        QUrl url = resolveQmlSourceUrl(src, view);
        if (!url.isEmpty()) view->setSource(url);
        if (view->status() == QQuickView::Error) {
            QString errs;
            for (const auto& e : view->errors()) errs += e.toString() + "\n";
            delete view;
            g_host->raise_error(rt, "ErreurFormat", ("Erreur QML : " + errs.toStdString()).c_str());
            return;
        }
        view->show();
        g_host->assign_out(out, wrapWidget(view, "vue_qml"));
    });

    reg("widget_qml", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString src = argQStr(a, n, 0, "source");
        int w = static_cast<int>(argInt(a, n, 1, "largeur", 320));
        int h = static_cast<int>(argInt(a, n, 2, "hauteur", 140));

        auto* qw = new QQuickWidget();
        if (const char* qp = std::getenv("QML_IMPORT_PATH"); qp && *qp) {
            qw->engine()->setImportPathList(QStringList{QString::fromUtf8(qp)});
        } else if (const char* qp2 = std::getenv("QML2_IMPORT_PATH"); qp2 && *qp2) {
            qw->engine()->setImportPathList(QStringList{QString::fromUtf8(qp2)});
        }
        qw->setResizeMode(QQuickWidget::SizeRootObjectToView);
        qw->setMinimumSize(w, h);
        auto* bridge = new HexalQmlBridge(qw);
        bridge->setObjectName("__hx_qml_bridge");
        qw->rootContext()->setContextProperty("hexal", bridge);

        QUrl url = resolveQmlSourceUrl(src, qw);
        if (!url.isEmpty()) qw->setSource(url);
        if (qw->status() == QQuickWidget::Error) {
            QString errs;
            for (const auto& e : qw->errors()) errs += e.toString() + "\n";
            delete qw;
            g_host->raise_error(rt, "ErreurFormat", ("Erreur QML : " + errs.toStdString()).c_str());
            return;
        }
        g_host->assign_out(out, wrapWidget(qw, "widget_qml"));
    });

    reg("viewport_3d", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        if (n < 1) {
            g_host->raise_error(rt, "ErreurValeur", "interface.viewport_3d(scene) attend une scène 3D issue de graphique3d.creer_scene().");
            return;
        }
        QWidget* w = extractWidget(a[0]);
        if (!w) {
            g_host->raise_error(rt, "ErreurType", "interface.viewport_3d() attend un objet Scene3D ou Viewport3D valide.");
            return;
        }
        int minW = static_cast<int>(argInt(a, n, 1, "largeur_min", 320));
        int minH = static_cast<int>(argInt(a, n, 2, "hauteur_min", 220));
        w->setMinimumSize(std::max(64, minW), std::max(64, minH));
        w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        g_host->assign_out(out, wrapWidget(w, "viewport_3d", false));
    });
}

// ============================================================================
// Module: `fenetres` (OS Window Management & Screen Queries)
// ============================================================================

void buildModFenetres(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("fenetres", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("minimiser", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 1) if (auto* w = extractWidget(a[0])) w->showMinimized();
        g_host->assign_out(out, hx_nul());
    });
    reg("maximiser", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 1) if (auto* w = extractWidget(a[0])) w->showMaximized();
        g_host->assign_out(out, hx_nul());
    });
    reg("restaurer", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 1) if (auto* w = extractWidget(a[0])) w->showNormal();
        g_host->assign_out(out, hx_nul());
    });
    reg("plein_ecran", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 1) if (auto* w = extractWidget(a[0])) w->showFullScreen();
        g_host->assign_out(out, hx_nul());
    });
    reg("normal", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 1) if (auto* w = extractWidget(a[0])) w->showNormal();
        g_host->assign_out(out, hx_nul());
    });
    reg("definir_opacite", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 2) if (auto* w = extractWidget(a[0])) w->setWindowOpacity(std::clamp(argNum(a, n, 1, "opacite", 1.0), 0.0, 1.0));
        g_host->assign_out(out, hx_nul());
    });
    reg("definir_titre", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 2) if (auto* w = extractWidget(a[0])) w->setWindowTitle(argQStr(a, n, 1, "titre"));
        g_host->assign_out(out, hx_nul());
    });
    reg("definir_icone", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        bool ok = false;
        if (n >= 2) if (auto* w = extractWidget(a[0])) {
            QString p = argQStr(a, n, 1, "chemin");
            if (QFileInfo::exists(p)) { w->setWindowIcon(QIcon(p)); ok = true; }
        }
        g_host->assign_out(out, hx_bool(ok));
    });
    reg("definir_sans_bordure", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 2) if (auto* w = extractWidget(a[0])) {
            bool frameless = argBool(a, n, 1, "actif", true);
            w->setWindowFlag(Qt::FramelessWindowHint, frameless);
            w->show();
        }
        g_host->assign_out(out, hx_nul());
    });
    reg("centrer", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        if (n >= 1) if (auto* w = extractWidget(a[0])) {
            if (auto* scr = QApplication::primaryScreen()) {
                QRect g = scr->availableGeometry();
                w->move(g.x() + (g.width() - w->width()) / 2, g.y() + (g.height() - w->height()) / 2);
            }
        }
        g_host->assign_out(out, hx_nul());
    });
    reg("focus", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n >= 1) if (auto* w = extractWidget(a[0])) { w->raise(); w->activateWindow(); }
        g_host->assign_out(out, hx_nul());
    });
    reg("taille_ecran", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        HxVal d = hx_nul();
        g_host->make_dict(nullptr, 0, &d);
        if (auto* scr = QApplication::primaryScreen()) {
            QRect g = scr->geometry();
            HxVal vw = hx_int(g.width()), vh = hx_int(g.height()), vd = hx_float(scr->devicePixelRatio());
            g_host->dict_set_str(&d, "largeur", &vw);
            g_host->dict_set_str(&d, "hauteur", &vh);
            g_host->dict_set_str(&d, "dpi_ratio", &vd);
        }
        g_host->assign_out(out, d);
    });
    reg("liste_ecrans", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        std::vector<HxVal> list;
        for (auto* scr : QApplication::screens()) {
            HxVal d = hx_nul();
            g_host->make_dict(nullptr, 0, &d);
            HxVal vn = makeQStr(scr->name());
            HxVal vw = hx_int(scr->geometry().width());
            HxVal vh = hx_int(scr->geometry().height());
            g_host->dict_set_str(&d, "nom", &vn);
            g_host->dict_set_str(&d, "largeur", &vw);
            g_host->dict_set_str(&d, "hauteur", &vh);
            g_host->release(&vn);
            list.push_back(d);
        }
        HxVal res = hx_nul();
        g_host->make_list(list.data(), static_cast<int64_t>(list.size()), &res);
        for (auto& x : list) g_host->release(&x);
        g_host->assign_out(out, res);
    });
}

// ============================================================================
// Module: `notifications` (Native OS System Tray Notifications)
// ============================================================================

void buildModNotifications(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("notifications", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("est_disponible", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        g_host->assign_out(out, hx_bool(QSystemTrayIcon::isSystemTrayAvailable()));
    });

    reg("envoyer", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = ensureQtApp();
        QString titre = argQStr(a, n, 0, "titre", "HEXAL");
        QString msg = argQStr(a, n, 1, "message");
        std::string kind = argStr(a, n, 2, "icone", "info");
        int ms = static_cast<int>(argInt(a, n, 3, "duree", 4000));

        if (!QSystemTrayIcon::isSystemTrayAvailable()) {
            g_host->assign_out(out, hx_bool(false));
            return;
        }
        if (!g_trayIcon) {
            g_trayIcon = new QSystemTrayIcon(app);
            QPixmap px(16, 16);
            px.fill(QColor("#4f7cff"));
            g_trayIcon->setIcon(QIcon(px));
            g_trayIcon->show();
        }
        auto ic = QSystemTrayIcon::Information;
        if (kind == "avertissement" || kind == "warning") ic = QSystemTrayIcon::Warning;
        else if (kind == "erreur" || kind == "critical") ic = QSystemTrayIcon::Critical;
        g_trayIcon->showMessage(titre, msg, ic, ms);
        g_host->assign_out(out, hx_bool(true));
    });
}

// ============================================================================
// Module: `presse_papiers` (Qt Cross-Platform Clipboard: Text + Images)
// ============================================================================

void buildModPressePapiers(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("presse_papiers", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("copier", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        if (auto* cb = QApplication::clipboard()) {
            cb->setText(argQStr(a, n, 0, "texte"));
            g_host->assign_out(out, hx_bool(true));
            return;
        }
        g_host->assign_out(out, hx_bool(false));
    });
    reg("lire", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        if (auto* cb = QApplication::clipboard()) {
            g_host->assign_out(out, makeQStr(cb->text()));
            return;
        }
        g_host->assign_out(out, makeStr(""));
    });
    reg("vider", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        if (auto* cb = QApplication::clipboard()) cb->clear();
        g_host->assign_out(out, hx_bool(true));
    });
    reg("contient_texte", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        auto* cb = QApplication::clipboard();
        g_host->assign_out(out, hx_bool(cb && !cb->text().isEmpty()));
    });
    reg("copier_image", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        auto* cb = QApplication::clipboard();
        if (!cb || n < 1) { g_host->assign_out(out, hx_bool(false)); return; }
        if (a[0].kind == HX_HANDLE) {
            if (auto* img = static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage"))) {
                cb->setImage(*img);
                g_host->assign_out(out, hx_bool(true));
                return;
            }
        }
        QImage img(argQStr(a, n, 0, "chemin"));
        if (!img.isNull()) { cb->setImage(img); g_host->assign_out(out, hx_bool(true)); return; }
        g_host->assign_out(out, hx_bool(false));
    });
}

} // namespace hxqt
