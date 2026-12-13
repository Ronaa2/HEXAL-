#include "qt/qt_common.hpp"

#include <QAudioOutput>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QMediaPlayer>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QSoundEffect>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QTransform>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace hxqt {

// ============================================================================
// Module: `audio` (Qt 6 Multimedia + System Beep)
// ============================================================================

struct AudioPlayerBox {
    QPointer<QMediaPlayer> player;
    QPointer<QAudioOutput> output;
};

static void audioDestroy(void* ptr) {
    auto* ab = static_cast<AudioPlayerBox*>(ptr);
    if (ab) {
        if (QCoreApplication::instance()) {
            if (ab->player) { ab->player->stop(); ab->player->deleteLater(); }
            if (ab->output) ab->output->deleteLater();
        }
        delete ab;
    }
}

static int audioMethod(HxRuntimeAPI*, void* ptr, const char*, const char* method,
                       const HxVal* args, int64_t argc, HxVal* out) {
    auto* ab = static_cast<AudioPlayerBox*>(ptr);
    if (!ab || !ab->player) { g_host->assign_out(out, hx_nul()); return 1; }
    std::string m(method);
    if (m == "charger") {
        QString p = argQStr(args, argc, 0, "chemin");
        QUrl url = QFileInfo::exists(p) ? QUrl::fromLocalFile(QFileInfo(p).absoluteFilePath()) : QUrl(p);
        ab->player->setSource(url);
        g_host->assign_out(out, hx_bool(true));
        return 1;
    }
    if (m == "jouer" || m == "demarrer") { ab->player->play(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "pauser") { ab->player->pause(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "arreter" || m == "stopper") { ab->player->stop(); g_host->assign_out(out, hx_nul()); return 1; }
    if (m == "definir_volume") {
        float vol = static_cast<float>(std::clamp(argNum(args, argc, 0, "volume", 1.0), 0.0, 1.0));
        if (ab->output) ab->output->setVolume(vol);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "volume") {
        g_host->assign_out(out, hx_float(ab->output ? ab->output->volume() : 0.0));
        return 1;
    }
    if (m == "position") { g_host->assign_out(out, hx_int(ab->player->position())); return 1; }
    if (m == "duree") { g_host->assign_out(out, hx_int(ab->player->duration())); return 1; }
    if (m == "en_lecture") { g_host->assign_out(out, hx_bool(ab->player->playbackState() == QMediaPlayer::PlayingState)); return 1; }
    return 0;
}

void buildModAudio(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("audio", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("bip", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        int freq = static_cast<int>(argInt(a, n, 0, "frequence", 800));
        int ms = static_cast<int>(argInt(a, n, 1, "duree", 150));
#ifdef _WIN32
        bool ok = Beep(static_cast<DWORD>(std::clamp(freq, 37, 32767)), static_cast<DWORD>(std::max(1, ms))) != 0;
        g_host->assign_out(out, hx_bool(ok));
#else
        ensureQtApp();
        QApplication::beep();
        g_host->assign_out(out, hx_bool(true));
        (void)freq; (void)ms;
#endif
    });

    reg("jouer_son", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = ensureQtApp();
        QString p = argQStr(a, n, 0, "chemin");
        if (!QFileInfo::exists(p)) { g_host->assign_out(out, hx_bool(false)); return; }
        auto* eff = new QSoundEffect(app);
        eff->setSource(QUrl::fromLocalFile(QFileInfo(p).absoluteFilePath()));
        eff->setVolume(static_cast<float>(std::clamp(argNum(a, n, 1, "volume", 1.0), 0.0, 1.0)));
        QObject::connect(eff, &QSoundEffect::playingChanged, eff, [eff]() {
            if (!eff->isPlaying()) eff->deleteLater();
        });
        eff->play();
        g_host->assign_out(out, hx_bool(true));
    });

    reg("creer_lecteur", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* app = ensureQtApp();
        auto* pl = new QMediaPlayer(app);
        auto* ao = new QAudioOutput(app);
        pl->setAudioOutput(ao);
        ao->setVolume(static_cast<float>(std::clamp(argNum(a, n, 1, "volume", 0.8), 0.0, 1.0)));
        QString p = argQStr(a, n, 0, "chemin");
        if (!p.isEmpty()) {
            QUrl url = QFileInfo::exists(p) ? QUrl::fromLocalFile(QFileInfo(p).absoluteFilePath()) : QUrl(p);
            pl->setSource(url);
        }
        auto* ab = new AudioPlayerBox{pl, ao};
        HxVal h = hx_nul();
        g_host->make_handle("LecteurAudio", ab, audioDestroy, audioMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h);
    });
}

// ============================================================================
// Module: `images` (Real QImage + QPainter Image Processing)
// ============================================================================

static void imageDestroy(void* ptr) {
    delete static_cast<QImage*>(ptr);
}

static int imageMethod(HxRuntimeAPI* rt, void* ptr, const char*, const char* method,
                       const HxVal* args, int64_t argc, HxVal* out);

static HxVal wrapImage(QImage img) {
    auto* p = new QImage(std::move(img));
    HxVal out = hx_nul();
    g_host->make_handle("QtImage", p, imageDestroy, imageMethod, nullptr, nullptr, &out);
    return out;
}

static int imageMethod(HxRuntimeAPI* rt, void* ptr, const char*, const char* method,
                       const HxVal* args, int64_t argc, HxVal* out) {
    auto* img = static_cast<QImage*>(ptr);
    if (!img) { g_host->assign_out(out, hx_nul()); return 1; }
    std::string m(method);

    if (m == "largeur") { g_host->assign_out(out, hx_int(img->width())); return 1; }
    if (m == "hauteur") { g_host->assign_out(out, hx_int(img->height())); return 1; }
    if (m == "sauvegarder") {
        QString p = argQStr(args, argc, 0, "chemin");
        int q = static_cast<int>(argInt(args, argc, 1, "qualite", -1));
        bool ok = img->save(p, nullptr, q);
        if (!ok) g_host->raise_error(rt, "ErreurFichier", ("Impossible de sauvegarder l'image : " + p.toStdString()).c_str());
        else g_host->assign_out(out, hx_bool(true));
        return 1;
    }
    if (m == "redimensionner") {
        int w = static_cast<int>(argInt(args, argc, 0, "largeur", img->width()));
        int h = static_cast<int>(argInt(args, argc, 1, "hauteur", img->height()));
        bool keep = argBool(args, argc, 2, "garder_ratio", false);
        QImage res = img->scaled(w, h, keep ? Qt::KeepAspectRatio : Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        g_host->assign_out(out, wrapImage(res));
        return 1;
    }
    if (m == "rogner") {
        int x = static_cast<int>(argInt(args, argc, 0, "x", 0));
        int y = static_cast<int>(argInt(args, argc, 1, "y", 0));
        int w = static_cast<int>(argInt(args, argc, 2, "largeur", img->width()));
        int h = static_cast<int>(argInt(args, argc, 3, "hauteur", img->height()));
        g_host->assign_out(out, wrapImage(img->copy(x, y, w, h)));
        return 1;
    }
    if (m == "pivoter") {
        double deg = argNum(args, argc, 0, "angle", 90.0);
        QTransform tr; tr.rotate(deg);
        g_host->assign_out(out, wrapImage(img->transformed(tr, Qt::SmoothTransformation)));
        return 1;
    }
    if (m == "niveaux_gris") {
        g_host->assign_out(out, wrapImage(img->convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32)));
        return 1;
    }
    if (m == "inverser_couleurs") {
        QImage cpy = img->copy();
        cpy.invertPixels(QImage::InvertRgb);
        g_host->assign_out(out, wrapImage(cpy));
        return 1;
    }
    if (m == "pixel") {
        int x = static_cast<int>(argInt(args, argc, 0, "x", 0));
        int y = static_cast<int>(argInt(args, argc, 1, "y", 0));
        if (!img->valid(x, y)) { g_host->raise_error(rt, "ErreurIndice", "Coordonnées de pixel hors limites."); return 1; }
        QColor c = img->pixelColor(x, y);
        HxVal d = hx_nul();
        g_host->make_dict(nullptr, 0, &d);
        HxVal r = hx_int(c.red()), g = hx_int(c.green()), b = hx_int(c.blue()), a = hx_int(c.alpha()), hx = makeQStr(c.name());
        g_host->dict_set_str(&d, "r", &r); g_host->dict_set_str(&d, "g", &g);
        g_host->dict_set_str(&d, "b", &b); g_host->dict_set_str(&d, "a", &a);
        g_host->dict_set_str(&d, "hex", &hx); g_host->release(&hx);
        g_host->assign_out(out, d);
        return 1;
    }
    if (m == "definir_pixel") {
        int x = static_cast<int>(argInt(args, argc, 0, "x", 0));
        int y = static_cast<int>(argInt(args, argc, 1, "y", 0));
        QColor c(argQStr(args, argc, 2, "couleur", "#ffffff"));
        if (img->valid(x, y)) img->setPixelColor(x, y, c);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "dessiner_rect") {
        QPainter p(img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(static_cast<int>(argInt(args, argc, 0, "x", 0)),
                   static_cast<int>(argInt(args, argc, 1, "y", 0)),
                   static_cast<int>(argInt(args, argc, 2, "largeur", 50)),
                   static_cast<int>(argInt(args, argc, 3, "hauteur", 50)),
                   QColor(argQStr(args, argc, 4, "couleur", "#4f7cff")));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "dessiner_cercle") {
        QPainter p(img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(argQStr(args, argc, 3, "couleur", "#4f7cff")));
        int cx = static_cast<int>(argInt(args, argc, 0, "x", 50));
        int cy = static_cast<int>(argInt(args, argc, 1, "y", 50));
        int r = static_cast<int>(argInt(args, argc, 2, "rayon", 25));
        p.drawEllipse(QPoint(cx, cy), r, r);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "dessiner_texte") {
        ensureQtApp();
        QPainter p(img);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QColor(argQStr(args, argc, 3, "couleur", "#ffffff")));
        QFont f = p.font();
        f.setPointSize(static_cast<int>(argInt(args, argc, 4, "taille", 14)));
        p.setFont(f);
        p.drawText(static_cast<int>(argInt(args, argc, 1, "x", 10)),
                   static_cast<int>(argInt(args, argc, 2, "y", 24)),
                   argQStr(args, argc, 0, "texte"));
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    return 0;
}

void buildModImages(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("images", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("creer", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        int w = std::max(1, static_cast<int>(argInt(a, n, 0, "largeur", 256)));
        int h = std::max(1, static_cast<int>(argInt(a, n, 1, "hauteur", 256)));
        QImage img(w, h, QImage::Format_ARGB32);
        img.fill(QColor(argQStr(a, n, 2, "couleur", "#00000000")));
        g_host->assign_out(out, wrapImage(std::move(img)));
    });
    reg("charger", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        QString p = argQStr(a, n, 0, "chemin");
        QImage img(p);
        if (img.isNull()) {
            g_host->raise_error(rt, "ErreurFichier", ("Impossible de charger l'image : " + p.toStdString()).c_str());
            return;
        }
        g_host->assign_out(out, wrapImage(img.convertToFormat(QImage::Format_ARGB32)));
    });
    reg("sauvegarder", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { g_host->raise_error(rt, "ErreurValeur", "images.sauvegarder(image, chemin) attendu."); return; }
        auto* img = static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage"));
        if (!img) { g_host->raise_error(rt, "ErreurType", "Image attendue."); return; }
        QString p = argQStr(a, n, 1, "chemin");
        g_host->assign_out(out, hx_bool(img->save(p)));
    });
    reg("largeur", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 1 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "Image attendue."); return; }
        g_host->assign_out(out, hx_int(img->width()));
    });
    reg("hauteur", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 1 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "Image attendue."); return; }
        g_host->assign_out(out, hx_int(img->height()));
    });
    reg("redimensionner", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 3 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "images.redimensionner(img, w, h) attendu."); return; }
        imageMethod(rt, img, "QtImage", "redimensionner", a + 1, n - 1, out);
    });
    reg("rogner", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 5 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "images.rogner(img, x, y, w, h) attendu."); return; }
        imageMethod(rt, img, "QtImage", "rogner", a + 1, n - 1, out);
    });
    reg("pivoter", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 2 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "images.pivoter(img, angle) attendu."); return; }
        imageMethod(rt, img, "QtImage", "pivoter", a + 1, n - 1, out);
    });
    reg("niveaux_gris", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 1 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "Image attendue."); return; }
        imageMethod(rt, img, "QtImage", "niveaux_gris", nullptr, 0, out);
    });
    reg("inverser_couleurs", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        auto* img = n >= 1 ? static_cast<QImage*>(g_host->get_handle_ptr(&a[0], "QtImage")) : nullptr;
        if (!img) { g_host->raise_error(rt, "ErreurType", "Image attendue."); return; }
        imageMethod(rt, img, "QtImage", "inverser_couleurs", nullptr, 0, out);
    });
}

// ============================================================================
// Module: `graphique` (2D QPainter Canvas + Data Visualization Charts!)
// ============================================================================

struct ChartPoint {
    QString label;
    double value;
};

static std::vector<ChartPoint> extractChartData(const HxVal& v) {
    std::vector<ChartPoint> pts;
    if (v.kind == HX_DICO) {
        int64_t n = g_host->dict_len(&v);
        for (int64_t i = 0; i < n; ++i) {
            HxVal k = hx_nul(), val = hx_nul();
            if (g_host->dict_entry(&v, i, &k, &val)) {
                double d = 0.0; g_host->val_to_double(&val, &d);
                pts.push_back({valToQStr(k), d});
                g_host->release(&k); g_host->release(&val);
            }
        }
    } else if (v.kind == HX_LISTE) {
        int64_t n = g_host->list_len(&v);
        for (int64_t i = 0; i < n; ++i) {
            HxVal it = hx_nul();
            if (g_host->list_get(&v, i, &it)) {
                if (it.kind == HX_DICO) {
                    HxVal kl = hx_nul(), kv = hx_nul();
                    QString lbl = QString::number(i + 1);
                    double d = 0.0;
                    if (g_host->dict_get_str(&it, "etiquette", &kl) || g_host->dict_get_str(&it, "nom", &kl)) {
                        lbl = valToQStr(kl); g_host->release(&kl);
                    }
                    if (g_host->dict_get_str(&it, "valeur", &kv)) {
                        g_host->val_to_double(&kv, &d); g_host->release(&kv);
                    }
                    pts.push_back({lbl, d});
                } else {
                    double d = 0.0; g_host->val_to_double(&it, &d);
                    pts.push_back({QString::number(i + 1), d});
                }
                g_host->release(&it);
            }
        }
    }
    return pts;
}

static void renderBarChart(HxCanvasWidget* cv, const std::vector<ChartPoint>& pts,
                           const QString& title, const QColor& barColor, const QColor& bg) {
    QImage& img = cv->image();
    img.fill(bg);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const int W = img.width(), H = img.height();

    // Title
    QFont tf("Segoe UI", 12, QFont::Bold);
    p.setFont(tf);
    p.setPen(QColor("#e6edf7"));
    p.drawText(QRect(16, 10, W - 32, 28), Qt::AlignLeft | Qt::AlignVCenter, title);

    const int padL = 52, padR = 20, padT = 48, padB = 42;
    const int plotW = std::max(10, W - padL - padR);
    const int plotH = std::max(10, H - padT - padB);

    double maxVal = 1.0;
    for (const auto& pt : pts) maxVal = std::max(maxVal, pt.value);

    // Grid lines
    QFont sf("Segoe UI", 9);
    p.setFont(sf);
    for (int g = 0; g <= 4; ++g) {
        int y = padT + plotH - (plotH * g) / 4;
        p.setPen(QPen(QColor("#2c3652"), 1, Qt::DashLine));
        p.drawLine(padL, y, W - padR, y);
        p.setPen(QColor("#8e9ec2"));
        double tickVal = (maxVal * g) / 4.0;
        p.drawText(QRect(4, y - 9, padL - 10, 18), Qt::AlignRight | Qt::AlignVCenter, QString::number(tickVal, 'f', 0));
    }

    if (!pts.empty()) {
        double slotW = static_cast<double>(plotW) / static_cast<double>(pts.size());
        double barW = std::max(8.0, slotW * 0.62);
        for (size_t i = 0; i < pts.size(); ++i) {
            double ratio = std::clamp(pts[i].value / maxVal, 0.0, 1.0);
            int bh = static_cast<int>(std::round(ratio * plotH));
            int bx = static_cast<int>(padL + i * slotW + (slotW - barW) / 2.0);
            int by = padT + plotH - bh;
            QPainterPath path;
            path.addRoundedRect(QRectF(bx, by, barW, std::max(2, bh)), 5, 5);
            p.fillPath(path, barColor);
            p.setPen(QColor("#d0dcf5"));
            p.drawText(QRect(static_cast<int>(padL + i * slotW), padT + plotH + 6, static_cast<int>(slotW), 24),
                       Qt::AlignCenter, pts[i].label);
            p.setPen(QColor("#ffffff"));
            p.drawText(QRect(bx - 6, std::max(padT - 18, by - 20), static_cast<int>(barW) + 12, 18),
                       Qt::AlignCenter, QString::number(pts[i].value, 'g', 4));
        }
    }
    cv->update();
}

static void renderLineChart(HxCanvasWidget* cv, const std::vector<ChartPoint>& pts,
                            const QString& title, const QColor& lineColor, const QColor& bg) {
    QImage& img = cv->image();
    img.fill(bg);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const int W = img.width(), H = img.height();

    p.setFont(QFont("Segoe UI", 12, QFont::Bold));
    p.setPen(QColor("#e6edf7"));
    p.drawText(QRect(16, 10, W - 32, 28), Qt::AlignLeft | Qt::AlignVCenter, title);

    const int padL = 52, padR = 24, padT = 48, padB = 42;
    const int plotW = std::max(10, W - padL - padR);
    const int plotH = std::max(10, H - padT - padB);

    double maxVal = 1.0;
    for (const auto& pt : pts) maxVal = std::max(maxVal, pt.value);

    p.setFont(QFont("Segoe UI", 9));
    for (int g = 0; g <= 4; ++g) {
        int y = padT + plotH - (plotH * g) / 4;
        p.setPen(QPen(QColor("#2c3652"), 1, Qt::DashLine));
        p.drawLine(padL, y, W - padR, y);
        p.setPen(QColor("#8e9ec2"));
        p.drawText(QRect(4, y - 9, padL - 10, 18), Qt::AlignRight | Qt::AlignVCenter, QString::number((maxVal * g) / 4.0, 'f', 0));
    }

    if (pts.size() >= 1) {
        QPolygonF poly;
        for (size_t i = 0; i < pts.size(); ++i) {
            double x = pts.size() == 1 ? (padL + plotW / 2.0) : (padL + (plotW * static_cast<double>(i)) / static_cast<double>(pts.size() - 1));
            double y = padT + plotH - std::clamp(pts[i].value / maxVal, 0.0, 1.0) * plotH;
            poly << QPointF(x, y);
        }
        // Subtle area fill
        QColor fill = lineColor; fill.setAlpha(45);
        QPolygonF area = poly;
        area << QPointF(poly.last().x(), padT + plotH) << QPointF(poly.first().x(), padT + plotH);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawPolygon(area);

        // Line stroke
        p.setPen(QPen(lineColor, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(poly);

        for (size_t i = 0; i < pts.size(); ++i) {
            p.setBrush(QColor("#ffffff"));
            p.setPen(QPen(lineColor, 2));
            p.drawEllipse(poly[static_cast<int>(i)], 4.5, 4.5);
            p.setPen(QColor("#b7c5e3"));
            p.drawText(QRect(static_cast<int>(poly[static_cast<int>(i)].x()) - 28, padT + plotH + 6, 56, 22),
                       Qt::AlignCenter, pts[i].label);
        }
    }
    cv->update();
}

static void renderPieChart(HxCanvasWidget* cv, const std::vector<ChartPoint>& pts,
                           const QString& title, const QColor& bg) {
    static const char* palette[] = { "#4f7cff", "#22c55e", "#f59e0b", "#ec4899", "#06b6d4", "#a855f7", "#ef4444" };
    QImage& img = cv->image();
    img.fill(bg);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    const int W = img.width(), H = img.height();

    p.setFont(QFont("Segoe UI", 12, QFont::Bold));
    p.setPen(QColor("#e6edf7"));
    p.drawText(QRect(16, 10, W - 32, 28), Qt::AlignLeft | Qt::AlignVCenter, title);

    double total = 0.0;
    for (const auto& pt : pts) if (pt.value > 0) total += pt.value;
    if (total <= 0) total = 1.0;

    int diam = std::max(40, std::min(W - 180, H - 72));
    QRect pieRect(24, 48 + (H - 64 - diam) / 2, diam, diam);
    int startAngle = 90 * 16;
    p.setFont(QFont("Segoe UI", 9.5));

    for (size_t i = 0; i < pts.size(); ++i) {
        double frac = std::max(0.0, pts[i].value) / total;
        int span = static_cast<int>(std::round(-frac * 360.0 * 16.0));
        QColor col(palette[i % 7]);
        p.setPen(QPen(bg, 2));
        p.setBrush(col);
        p.drawPie(pieRect, startAngle, span);
        startAngle += span;

        // Legend entry
        int lx = pieRect.right() + 24;
        int ly = 56 + static_cast<int>(i) * 24;
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawRoundedRect(lx, ly + 3, 12, 12, 3, 3);
        p.setPen(QColor("#d0dcf5"));
        p.drawText(lx + 20, ly + 13, QString("%1 (%2%)").arg(pts[i].label).arg(std::round(frac * 100.0)));
    }
    cv->update();
}

int dispatchCanvasMethod(HxCanvasWidget* cv, HxRuntimeAPI*, const std::string& m,
                         const HxVal* args, int64_t argc, HxVal* out) {
    if (m == "effacer") {
        cv->image().fill(QColor(argQStr(args, argc, 0, "couleur", "#141824")));
        cv->update();
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "rectangle") {
        QPainter p(&cv->image());
        p.setRenderHint(QPainter::Antialiasing, true);
        int x = static_cast<int>(argInt(args, argc, 0, "x", 0));
        int y = static_cast<int>(argInt(args, argc, 1, "y", 0));
        int w = static_cast<int>(argInt(args, argc, 2, "largeur", 50));
        int h = static_cast<int>(argInt(args, argc, 3, "hauteur", 50));
        QColor col(argQStr(args, argc, 4, "couleur", "#4f7cff"));
        int rad = static_cast<int>(argInt(args, argc, 5, "rayon", 0));
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        if (rad > 0) p.drawRoundedRect(x, y, w, h, rad, rad);
        else p.drawRect(x, y, w, h);
        cv->update();
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "cercle") {
        QPainter p(&cv->image());
        p.setRenderHint(QPainter::Antialiasing, true);
        int x = static_cast<int>(argInt(args, argc, 0, "x", 50));
        int y = static_cast<int>(argInt(args, argc, 1, "y", 50));
        int r = static_cast<int>(argInt(args, argc, 2, "rayon", 25));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(argQStr(args, argc, 3, "couleur", "#22c55e")));
        p.drawEllipse(QPoint(x, y), r, r);
        cv->update();
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "ligne") {
        QPainter p(&cv->image());
        p.setRenderHint(QPainter::Antialiasing, true);
        int x1 = static_cast<int>(argInt(args, argc, 0, "x1", 0));
        int y1 = static_cast<int>(argInt(args, argc, 1, "y1", 0));
        int x2 = static_cast<int>(argInt(args, argc, 2, "x2", 100));
        int y2 = static_cast<int>(argInt(args, argc, 3, "y2", 100));
        QColor col(argQStr(args, argc, 4, "couleur", "#e6edf7"));
        int ep = static_cast<int>(argInt(args, argc, 5, "epaisseur", 2));
        p.setPen(QPen(col, ep, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(x1, y1, x2, y2);
        cv->update();
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "texte") {
        QPainter p(&cv->image());
        p.setRenderHint(QPainter::Antialiasing, true);
        QString txt = argQStr(args, argc, 0, "texte");
        int x = static_cast<int>(argInt(args, argc, 1, "x", 10));
        int y = static_cast<int>(argInt(args, argc, 2, "y", 24));
        QColor col(argQStr(args, argc, 3, "couleur", "#ffffff"));
        int sz = static_cast<int>(argInt(args, argc, 4, "taille", 13));
        p.setPen(col);
        p.setFont(QFont("Segoe UI", sz));
        p.drawText(x, y, txt);
        cv->update();
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (m == "exporter_png") {
        bool ok = cv->image().save(argQStr(args, argc, 0, "chemin"), "PNG");
        g_host->assign_out(out, hx_bool(ok));
        return 1;
    }
    if (m == "mettre_a_jour_barres" || m == "mettre_a_jour_ligne" || m == "mettre_a_jour_camembert") {
        HxVal dv = hx_nul();
        std::vector<ChartPoint> pts;
        if (argVal(args, argc, 0, "donnees", dv)) { pts = extractChartData(dv); g_host->release(&dv); }
        QString title = argQStr(args, argc, 1, "titre", cv->property("__hx_chart_title").toString());
        QColor col(argQStr(args, argc, 2, "couleur", cv->property("__hx_chart_color").toString().isEmpty() ? "#4f7cff" : cv->property("__hx_chart_color").toString()));
        QColor bg(argQStr(args, argc, -1, "fond", "#1c2233"));
        if (m == "mettre_a_jour_barres") renderBarChart(cv, pts, title, col, bg);
        else if (m == "mettre_a_jour_ligne") renderLineChart(cv, pts, title, col, bg);
        else renderPieChart(cv, pts, title, bg);
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    return 0;
}

void buildModGraphique(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("graphique", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("creer_canvas", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        int w = static_cast<int>(argInt(a, n, 0, "largeur", 520));
        int h = static_cast<int>(argInt(a, n, 1, "hauteur", 320));
        auto* cv = new HxCanvasWidget(w, h);
        QString bg = argQStr(a, n, 2, "fond", "#1c2233");
        cv->image().fill(QColor(bg));
        g_host->assign_out(out, wrapWidget(cv, "canvas"));
    });

    reg("graphique_barres", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        HxVal dv = hx_nul();
        std::vector<ChartPoint> pts;
        if (argVal(a, n, 0, "donnees", dv)) { pts = extractChartData(dv); g_host->release(&dv); }
        QString title = argQStr(a, n, 1, "titre", "Graphique en barres");
        QColor col(argQStr(a, n, 2, "couleur", "#4f7cff"));
        int w = static_cast<int>(argInt(a, n, 3, "largeur", 480));
        int h = static_cast<int>(argInt(a, n, 4, "hauteur", 260));
        QColor bg(argQStr(a, n, -1, "fond", "#1c2233"));
        auto* cv = new HxCanvasWidget(w, h);
        cv->setProperty("__hx_chart_title", title);
        cv->setProperty("__hx_chart_color", col.name());
        renderBarChart(cv, pts, title, col, bg);
        g_host->assign_out(out, wrapWidget(cv, "graphique_barres"));
    });

    reg("graphique_ligne", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        HxVal dv = hx_nul();
        std::vector<ChartPoint> pts;
        if (argVal(a, n, 0, "donnees", dv)) { pts = extractChartData(dv); g_host->release(&dv); }
        QString title = argQStr(a, n, 1, "titre", "Courbe");
        QColor col(argQStr(a, n, 2, "couleur", "#22c55e"));
        int w = static_cast<int>(argInt(a, n, 3, "largeur", 480));
        int h = static_cast<int>(argInt(a, n, 4, "hauteur", 260));
        QColor bg(argQStr(a, n, -1, "fond", "#1c2233"));
        auto* cv = new HxCanvasWidget(w, h);
        cv->setProperty("__hx_chart_title", title);
        cv->setProperty("__hx_chart_color", col.name());
        renderLineChart(cv, pts, title, col, bg);
        g_host->assign_out(out, wrapWidget(cv, "graphique_ligne"));
    });

    reg("graphique_camembert", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        HxVal dv = hx_nul();
        std::vector<ChartPoint> pts;
        if (argVal(a, n, 0, "donnees", dv)) { pts = extractChartData(dv); g_host->release(&dv); }
        QString title = argQStr(a, n, 1, "titre", "Répartition");
        int w = static_cast<int>(argInt(a, n, 2, "largeur", 460));
        int h = static_cast<int>(argInt(a, n, 3, "hauteur", 260));
        QColor bg(argQStr(a, n, -1, "fond", "#1c2233"));
        auto* cv = new HxCanvasWidget(w, h);
        cv->setProperty("__hx_chart_title", title);
        renderPieChart(cv, pts, title, bg);
        g_host->assign_out(out, wrapWidget(cv, "graphique_camembert"));
    });
}

// ============================================================================
// Module: `base_de_donnees` (Real SQLite3 via Qt6::Sql QSQLITE)
// ============================================================================

struct SqlConnBox {
    QString connName;
    bool open = false;
    ~SqlConnBox() {
        if (open) {
            {
                QSqlDatabase db = QSqlDatabase::database(connName, false);
                if (db.isOpen()) db.close();
            }
            QSqlDatabase::removeDatabase(connName);
            open = false;
        }
    }
};

static std::atomic<int64_t> g_dbSeq{1};

static void sqlDestroy(void* ptr) {
    delete static_cast<SqlConnBox*>(ptr);
}

static bool bindSqlParams(QSqlQuery& q, const HxVal* args, int64_t argc) {
    HxVal pv = hx_nul();
    if (!argVal(args, argc, 1, "parametres", pv)) return true;
    if (pv.kind == HX_LISTE) {
        int64_t cnt = g_host->list_len(&pv);
        for (int64_t i = 0; i < cnt; ++i) {
            HxVal item = hx_nul();
            if (g_host->list_get(&pv, i, &item)) {
                q.addBindValue(hxValToVariant(item));
                g_host->release(&item);
            }
        }
    } else if (pv.kind == HX_DICO) {
        int64_t cnt = g_host->dict_len(&pv);
        for (int64_t i = 0; i < cnt; ++i) {
            HxVal k = hx_nul(), v = hx_nul();
            if (g_host->dict_entry(&pv, i, &k, &v)) {
                QString key = valToQStr(k);
                if (!key.startsWith(':')) key = ":" + key;
                q.bindValue(key, hxValToVariant(v));
                g_host->release(&k); g_host->release(&v);
            }
        }
    }
    g_host->release(&pv);
    return true;
}

static int sqlMethod(HxRuntimeAPI* rt, void* ptr, const char*, const char* method,
                     const HxVal* args, int64_t argc, HxVal* out) {
    auto* box = static_cast<SqlConnBox*>(ptr);
    if (!box) { g_host->assign_out(out, hx_nul()); return 1; }
    std::string m(method);

    if (m == "fermer") {
        if (box->open) {
            {
                QSqlDatabase db = QSqlDatabase::database(box->connName, false);
                if (db.isOpen()) db.close();
            }
            QSqlDatabase::removeDatabase(box->connName);
            box->open = false;
        }
        g_host->assign_out(out, hx_nul());
        return 1;
    }
    if (!box->open) {
        g_host->raise_error(rt, "ErreurSysteme", "Base de données SQLite fermée.");
        return 1;
    }
    QSqlDatabase db = QSqlDatabase::database(box->connName, false);

    if (m == "executer") {
        QString sql = argQStr(args, argc, 0, "sql");
        QSqlQuery q(db);
        if (!q.prepare(sql)) {
            g_host->raise_error(rt, "ErreurFormat", ("SQL prepare erreur : " + q.lastError().text().toStdString()).c_str());
            return 1;
        }
        bindSqlParams(q, args, argc);
        if (!q.exec()) {
            g_host->raise_error(rt, "ErreurSysteme", ("SQL erreur : " + q.lastError().text().toStdString()).c_str());
            return 1;
        }
        int64_t rows = q.numRowsAffected();
        g_host->assign_out(out, hx_int(rows >= 0 ? rows : 0));
        return 1;
    }
    if (m == "requete") {
        QString sql = argQStr(args, argc, 0, "sql");
        QSqlQuery q(db);
        if (!q.prepare(sql)) {
            g_host->raise_error(rt, "ErreurFormat", ("SQL prepare erreur : " + q.lastError().text().toStdString()).c_str());
            return 1;
        }
        bindSqlParams(q, args, argc);
        if (!q.exec()) {
            g_host->raise_error(rt, "ErreurSysteme", ("SQL erreur : " + q.lastError().text().toStdString()).c_str());
            return 1;
        }
        std::vector<HxVal> rows;
        QSqlRecord rec = q.record();
        int cols = rec.count();
        while (q.next()) {
            HxVal rowDict = hx_nul();
            g_host->make_dict(nullptr, 0, &rowDict);
            for (int c = 0; c < cols; ++c) {
                QByteArray cname = rec.fieldName(c).toUtf8();
                HxVal fv = variantToHxVal(q.value(c));
                g_host->dict_set_str(&rowDict, cname.constData(), &fv);
                g_host->release(&fv);
            }
            rows.push_back(rowDict);
        }
        HxVal resList = hx_nul();
        g_host->make_list(rows.data(), static_cast<int64_t>(rows.size()), &resList);
        for (auto& r : rows) g_host->release(&r);
        g_host->assign_out(out, resList);
        return 1;
    }
    if (m == "debut_transaction") { g_host->assign_out(out, hx_bool(db.transaction())); return 1; }
    if (m == "valider") { g_host->assign_out(out, hx_bool(db.commit())); return 1; }
    if (m == "annuler") { g_host->assign_out(out, hx_bool(db.rollback())); return 1; }
    if (m == "tables") {
        QStringList ts = db.tables();
        std::vector<HxVal> items;
        for (const auto& t : ts) items.push_back(makeQStr(t));
        HxVal l = hx_nul();
        g_host->make_list(items.data(), static_cast<int64_t>(items.size()), &l);
        for (auto& x : items) g_host->release(&x);
        g_host->assign_out(out, l);
        return 1;
    }
    return 0;
}

void buildModBaseDeDonnees(HxRuntimeAPI*, HxVal* outMod) {
    g_host->make_module_obj("base_de_donnees", outMod);
    auto reg = [&](const char* name, HxExtModuleFn fn) { g_host->module_add_fn(outMod, name, fn); };

    reg("pilotes", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        ensureQtApp();
        QStringList drvs = QSqlDatabase::drivers();
        std::vector<HxVal> items;
        for (const auto& d : drvs) items.push_back(makeQStr(d));
        HxVal l = hx_nul();
        g_host->make_list(items.data(), static_cast<int64_t>(items.size()), &l);
        for (auto& x : items) g_host->release(&x);
        g_host->assign_out(out, l);
    });

    reg("ouvrir", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensureQtApp();
        QString path = argQStr(a, n, 0, "chemin", ":memory:");
        QString cname = QString("hexal_sql_%1").arg(g_dbSeq.fetch_add(1));
        QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", cname);
        db.setDatabaseName(path);
        if (!db.open()) {
            std::string err = db.lastError().text().toStdString();
            QSqlDatabase::removeDatabase(cname);
            g_host->raise_error(rt, "ErreurSysteme", ("Impossible d'ouvrir SQLite '" + path.toStdString() + "' : " + err).c_str());
            return;
        }
        auto* box = new SqlConnBox{cname, true};
        HxVal h = hx_nul();
        g_host->make_handle("BaseSQLite", box, sqlDestroy, sqlMethod, nullptr, nullptr, &h);
        g_host->assign_out(out, h);
    });
}

} // namespace hxqt

// ============================================================================
// Exported C ABI Entry Point of `hexal_qt6.dll` / `libhexal_qt6.so` / `.dylib`
// ============================================================================

#ifdef _WIN32
#define HX_EXT_EXPORT __declspec(dllexport)
#else
#define HX_EXT_EXPORT __attribute__((visibility("default")))
#endif

extern "C" HX_EXT_EXPORT int hx_extension_get_module(
    const HxHostAPI* host, HxRuntimeAPI* rt, const char* mod_name, HxVal* out_mod) {
    if (!host || host->abi_version != HX_EXT_ABI_VERSION || !mod_name || !out_mod) {
        return 0;
    }
    hxqt::g_host = host;
    hxqt::g_rt = rt;
    std::string m(mod_name);

    if (m == "interface") { hxqt::buildModInterface(rt, out_mod); return 1; }
    if (m == "fenetres") { hxqt::buildModFenetres(rt, out_mod); return 1; }
    if (m == "notifications") { hxqt::buildModNotifications(rt, out_mod); return 1; }
    if (m == "presse_papiers") { hxqt::buildModPressePapiers(rt, out_mod); return 1; }
    if (m == "audio") { hxqt::buildModAudio(rt, out_mod); return 1; }
    if (m == "images") { hxqt::buildModImages(rt, out_mod); return 1; }
    if (m == "graphique") { hxqt::buildModGraphique(rt, out_mod); return 1; }
    if (m == "base_de_donnees") { hxqt::buildModBaseDeDonnees(rt, out_mod); return 1; }
    return 0;
}

extern "C" HX_EXT_EXPORT void hx_extension_shutdown() {
    hxqt::shutdownQtApp();
}
