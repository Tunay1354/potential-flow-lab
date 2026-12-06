// test_export.cpp — V2-18: File → Export. The figure (PNG 1× … 4×, SVG, PDF, backgrounds, light colours from the
// dark theme, axes on four sides), the data (1.x's numbers and CSV dialect, the tables), the animation (our own GIF
// encoder, MP4 by ffmpeg, cancel), the window's commands (File menu, the bar's Export menu, remembered options) and
// the command line (Flowy scene --figure / --data).
#include "app_settings.h"
#include "dev/compare_1x.h"
#include "export/cli_export.h"
#include "export/data_tables.h"
#include "export/figure.h"
#include "export/gif_writer.h"
#include "export/video_writer.h"
#include "model/scene_file.h"
#include "physics/stagnation.h"
#include "plot/plot_widget.h"
#include "plot/pulse_lines.h"
#include "theme/theme.h"
#include "window/export_dialogs.h"
#include "window/main_window.h"
#include "window/plot_card.h"

#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMenuBar>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QToolButton>
#include <QXmlStreamReader>
#include <QtTest>

#include <cmath>

using namespace flowy;
using namespace flowy::exporting;
using physics::Scene;

namespace {
const char *LIFTING = "1 Verification cases (assignment)/08_lifting_cylinder.pflow";

QString presetPath(const char *relative) {
    return QString::fromStdString(dev::repoDir() + "/presets/" + relative);
}
Scene preset(const char *relative) { return model::loadScene(dev::repoDir() + "/presets/" + relative).elements; }

void setUp(plot::PlotWidget &w, const Scene &s, const Theme &theme = Theme::light()) {
    w.resize(900, 640);
    w.applyTheme(theme);
    w.setElements(s);
    w.setView({-4, 4, -3, 3});
    w.prepareFrame();
}

void waitFeatures(plot::PlotWidget &w) {
    QElapsedTimer t;
    t.start();
    while ((w.featuresPending() || w.pulsesPending()) && t.elapsed() < 60000)
        QTest::qWait(20);
}

std::vector<QStringList> readCsv(const QString &path, QChar sep = QLatin1Char(',')) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QString text = QString::fromUtf8(f.readAll());
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);
    std::vector<QStringList> rows;
    for (const QString &line : text.split(QStringLiteral("\r\n"), Qt::SkipEmptyParts))
        rows.push_back(line.split(sep));         // (no quoted fields in these tables)
    return rows;
}

QColor corner(const QString &png) { return QImage(png).pixelColor(2, 2); }
}  // namespace

class TestExport : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        loadBundledFonts();                      // (the figures' axes: the program's fonts, as in the window)
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    // ------------------------------------------------------------------------------------------------ numbers, CSV
    void numbersAsPythonWritesThem() {
        // repr(round(x, 10)) in 1.x
        QCOMPARE(pyNumber(0.0), QStringLiteral("0.0"));
        QCOMPARE(pyNumber(1.0), QStringLiteral("1.0"));
        QCOMPARE(pyNumber(-2.5), QStringLiteral("-2.5"));
        QCOMPARE(pyNumber(0.1 + 0.2), QStringLiteral("0.3"));
        QCOMPARE(pyNumber(1234.5), QStringLiteral("1234.5"));
        QCOMPARE(pyNumber(1e-4), QStringLiteral("0.0001"));
        QCOMPARE(pyNumber(2.5e-5), QStringLiteral("2.5e-05"));
        QCOMPARE(pyNumber(1e16), QStringLiteral("1e+16"));
        QCOMPARE(pyNumber(123456789.0), QStringLiteral("123456789.0"));
        QCOMPARE(pyNumber(1.0 / 3.0), QStringLiteral("0.3333333333"));
        QCOMPARE(pyNumber(-1e-12), QStringLiteral("-0.0"));
        QCOMPARE(pyNumber(std::nan("")), QString());
        QCOMPARE(pyNumber(INFINITY), QString());
    }

    void csvDialect() {
        QTemporaryDir dir;
        Table t{{QStringLiteral("x [m]"), QStringLiteral("name")},
                {{pyNumber(1.25), QStringLiteral("Γ, μ")}, {pyNumber(-0.5), QStringLiteral("plain")}}};
        const QString comma = dir.filePath(QStringLiteral("c.csv")), semi = dir.filePath(QStringLiteral("s.csv"));
        QVERIFY(writeCsv(comma, t, QLatin1Char(',')));
        QVERIFY(writeCsv(semi, t, QLatin1Char(';')));
        QFile f(comma);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray bytes = f.readAll();
        QVERIFY(bytes.startsWith("\xEF\xBB\xBF"));                         // UTF-8 BOM (Excel shows Γ)
        QCOMPARE(QString::fromUtf8(bytes.mid(3)),
                 QStringLiteral("x [m],name\r\n1.25,\"Γ, μ\"\r\n-0.5,plain\r\n"));   // (Python csv quoting)
        QFile g(semi);
        QVERIFY(g.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(g.readAll().mid(3)), QStringLiteral("x [m];name\r\n1,25;Γ, μ\r\n-0,5;plain\r\n"));
    }

    void dataTablesOfTheLiftingCylinder() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        waitFeatures(w);
        QTemporaryDir dir;
        DataInputs in;
        in.elements = w.elements();
        in.view = w.view();
        in.stagnation = w.features().points;
        in.gridNx = 21;
        in.streamlines = plot::drawnStreamlines(in.elements, in.view, int(w.dataRect().width()), w.streamSettings());
        const QStringList written = exportData(dir.filePath(QStringLiteral("scene.csv")),
                                               {QStringLiteral("elements"), QStringLiteral("stagnation"),
                                                QStringLiteral("streamlines"), QStringLiteral("field")},
                                               in);
        QCOMPARE(written.size(), 4);
        QVERIFY(written[0].endsWith(QStringLiteral("scene_elements.csv")));
        const auto el = readCsv(dir.filePath(QStringLiteral("scene_elements.csv")));
        QCOMPARE(el[0].mid(0, 3), (QStringList{QStringLiteral("index"), QStringLiteral("type"), QStringLiteral("enabled")}));
        QCOMPARE(el.size(), in.elements.size() + 1);
        const auto st = readCsv(dir.filePath(QStringLiteral("scene_stagnation.csv")));
        QCOMPARE(st.size(), in.stagnation.size() + 1);
        QVERIFY(in.stagnation.size() == 2);
        for (size_t i = 0; i < in.stagnation.size(); ++i) {   // the same points, written to 10 decimals
            QVERIFY(std::abs(st[i + 1][1].toDouble() - in.stagnation[i].z.real()) < 1e-9);
            QVERIFY(std::abs(st[i + 1][2].toDouble() - in.stagnation[i].z.imag()) < 1e-9);
        }
        const auto fl = readCsv(dir.filePath(QStringLiteral("scene_field.csv")));
        QCOMPARE(fl[0].mid(0, 4), (QStringList{QStringLiteral("x [m]"), QStringLiteral("y [m]"), QStringLiteral("u [m/s]"),
                                               QStringLiteral("v [m/s]")}));
        QSet<QString> ys;
        int empty = 0;
        for (size_t r = 1; r < fl.size(); ++r) {
            ys.insert(fl[r][1]);
            if (fl[r][2].isEmpty()) {            // empty only on the vortex's centre (inside the cylinder 1.x writes
                ++empty;                         // the flow too: nothing there is solid)
                QVERIFY(std::hypot(fl[r][0].toDouble(), fl[r][1].toDouble()) < 1e-6);
            }
        }
        QCOMPARE(int(fl.size()) - 1, 21 * int(ys.size()));
        QVERIFY(empty <= 1);
        const auto far = fl[1 + size_t(ys.size() / 2) * 21];    // x = −4, the middle row: far upstream u ≈ V∞
        QVERIFY2(std::abs(far[2].toDouble() - 1.0) < 0.15, qPrintable(far.join(QLatin1Char(' '))));
        const auto sl = readCsv(dir.filePath(QStringLiteral("scene_streamlines.csv")));
        QCOMPARE(sl[0], (QStringList{QStringLiteral("line"), QStringLiteral("point"), QStringLiteral("x [m]"),
                                     QStringLiteral("y [m]")}));
        QVERIFY(sl.size() > 100);
        for (size_t r = 1; r < sl.size(); r += 97) {   // every point inside the view
            const double x = sl[r][2].toDouble(), y = sl[r][3].toDouble();
            const plot::Rect &v = in.view;
            QVERIFY2(x >= v.x0 - 1e-9 && x <= v.x1 + 1e-9 && y >= v.y0 - 1e-9 && y <= v.y1 + 1e-9,
                     qPrintable(QStringLiteral("%1 %2 in %3 %4 %5 %6").arg(x).arg(y).arg(v.x0).arg(v.x1).arg(v.y0).arg(v.y1)));
        }
    }

    // ------------------------------------------------------------------------------------------------ the figure
    void pngSizeFollowsTheScale() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        waitFeatures(w);
        QTemporaryDir dir;
        const QSize s = w.figureSize(false);
        for (double k : {1.0, 3.0}) {
            const QString path = dir.filePath(QStringLiteral("f%1.png").arg(k));
            FigureOptions o;
            o.scale = k;
            o.mirror = false;
            QVERIFY(renderFigure(w, path, o));
            const QImage img(path);
            QVERIFY(std::abs(img.width() - k * s.width()) <= k && std::abs(img.height() - k * s.height()) <= k);
            QCOMPARE(img.width(), figurePixelsW(w, k, false));
        }
        // axes on four sides: the plot area in the middle of a bigger picture
        const QSize m = w.figureSize(true);
        QVERIFY(m.width() > s.width() && m.height() > s.height());
        const QRectF area = w.dataRect().translated(w.figureOffset(true));
        QVERIFY(std::abs(area.left() - (m.width() - area.right())) <= 1.0);
        QVERIFY(std::abs(area.top() - (m.height() - area.bottom())) <= 1.0);
    }

    void pngLinesGrowWithTheScale() {
        // a 3× PNG looks like the screen, only sharper: a streamline is about 3× wider in pixels
        plot::PlotWidget w;
        Scene s{physics::Element::make(physics::ElementType::Uniform)};
        setUp(w, s);
        QTemporaryDir dir;
        std::vector<double> widths;
        for (double k : {1.0, 3.0}) {
            const QString path = dir.filePath(QStringLiteral("u%1.png").arg(k));
            FigureOptions o;
            o.scale = k;
            o.background = Background::White;
            QVERIFY(renderFigure(w, path, o));
            const QImage img(path);
            const int x = img.width() / 2 + int(7 * k);   // (off the grid's middle line)
            // each line's ink across it (Σ darkness: its width in pixels, the antialiased edges counted in part)
            std::vector<double> runs;
            double ink = 0;
            for (int y = 0; y < img.height(); ++y) {
                const double d = (255 - img.pixelColor(x, y).lightness()) / 255.0;
                if (d > 0.02)
                    ink += d;
                else if (ink > 0) {
                    if (ink > 0.5)               // (the faint nested lines left out)
                        runs.push_back(ink);
                    ink = 0;
                }
            }
            QVERIFY(runs.size() > 5);
            std::nth_element(runs.begin(), runs.begin() + long(runs.size() / 2), runs.end());
            widths.push_back(runs[runs.size() / 2]);
        }
        QVERIFY2(widths[1] >= 2.5 * widths[0] && widths[1] <= 3.5 * widths[0], qPrintable(QStringLiteral("%1 %2").arg(widths[0]).arg(widths[1])));
    }

    void backgroundsAndLightColours() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING), Theme::dark());
        waitFeatures(w);
        QTemporaryDir dir;
        auto shot = [&](Background b, bool light) {
            FigureOptions o;
            o.scale = 1;
            o.background = b;
            o.light = light;
            const QString path = dir.filePath(QStringLiteral("b.png"));
            QFile::remove(path);
            renderFigure(w, path, o);
            return corner(path);
        };
        QCOMPARE(shot(Background::White, false).name(), QStringLiteral("#ffffff"));
        QCOMPARE(shot(Background::Paper, false).name(), Theme::dark().color("plot_bg").name());
        QCOMPARE(shot(Background::Transparent, false).alpha(), 0);
        QCOMPARE(shot(Background::Paper, true).name(), Theme::light().color("plot_bg").name());
        QCOMPARE(w.theme()->name(), QStringLiteral("dark"));   // the screen stays dark
    }

    void svgIsClippedToThePlotArea() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        waitFeatures(w);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("f.svg"));
        FigureOptions o;
        o.format = QStringLiteral("svg");
        QVERIFY(renderFigure(w, path, o));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(f.readAll());
        QVERIFY(text.startsWith(QStringLiteral("<?xml")));
        QVERIFY(text.contains(QStringLiteral("<clipPath id=\"plot-area\">")));
        QVERIFY(text.contains(QStringLiteral("clip-path=\"url(#plot-area)\"")));
        QVERIFY(text.contains(QStringLiteral("<path")));             // the axes and symbols: vectors
        QVERIFY(text.contains(QStringLiteral("<image")));            // the per-pixel layers: a picture
        QVERIFY(text.contains(QStringLiteral("IBM Plex Mono, Consolas")));   // font fallback on other computers
        QXmlStreamReader xml(text);
        while (!xml.atEnd())
            xml.readNext();
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));   // well-formed
    }

    void pdfIsWritten() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        waitFeatures(w);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("f.pdf"));
        FigureOptions o;
        o.format = QStringLiteral("pdf");
        QVERIFY(renderFigure(w, path, o));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.read(5), QByteArray("%PDF-"));
        QVERIFY(f.size() > 10000);
    }

    void unknownFormatAndUnwritablePath() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        FigureOptions o;
        o.format = QStringLiteral("bmp");
        QString error;
        QVERIFY(!renderFigure(w, QStringLiteral("/tmp/x.bmp"), o, &error));
        QVERIFY(error.contains(QStringLiteral("bmp")));
        o.format = QStringLiteral("png");
        QVERIFY(!renderFigure(w, QStringLiteral("/no/such/folder/x.png"), o, &error));
        QVERIFY(!error.isEmpty());
    }

    // ------------------------------------------------------------------------------------------------ animation
    void gifWriterRoundTrip() {
        // three frames of a few colours: decoded exactly (fewer than 255 colours: no rounding)
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("t.gif"));
        GifWriter gif;
        QVERIFY(gif.open(path, 37, 23, 25));
        std::vector<QImage> frames;
        for (int f = 0; f < 3; ++f) {
            QImage img(37, 23, QImage::Format_RGB32);   // (the colours of frame 1 moved: the palette is frame 1's)
            for (int y = 0; y < 23; ++y)
                for (int x = 0; x < 37; ++x)
                    img.setPixelColor(x, y, QColor::fromHsv(((x + y + 5 * f) % 12) * 30, 200, 120 + 10 * (x % 3)));
            frames.push_back(img);
            QVERIFY(gif.add(img));
        }
        QVERIFY(gif.close());
        QImageReader r(path);
        QCOMPARE(r.imageCount(), 3);
        for (int f = 0; f < 3; ++f) {
            const QImage got = r.read().convertToFormat(QImage::Format_RGB32);
            QCOMPARE(got.size(), QSize(37, 23));
            for (int y = 0; y < 23; ++y)
                for (int x = 0; x < 37; ++x)
                    QCOMPARE(got.pixel(x, y), frames[size_t(f)].pixel(x, y));
        }
    }

    void gifWriterManyColours() {
        // a smooth gradient (thousands of colours): 255 colours chosen by median cut, every pixel close
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("g.gif"));
        GifWriter gif;
        QVERIFY(gif.open(path, 256, 64, 20));
        QImage img(256, 64, QImage::Format_RGB32);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 256; ++x)
                img.setPixel(x, y, qRgb(x, 4 * y, 255 - x));
        QVERIFY(gif.add(img));
        QVERIFY(gif.close());
        const QImage got = QImage(path).convertToFormat(QImage::Format_RGB32);
        int worst = 0;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 256; ++x) {
                const QRgb a = got.pixel(x, y), b = img.pixel(x, y);
                worst = std::max({worst, std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)),
                                  std::abs(qBlue(a) - qBlue(b))});
            }
        QVERIFY2(worst <= 24, qPrintable(QString::number(worst)));
    }

    void gifOfTheParticles() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        w.setAnimMode(plot::PlotWidget::AnimMode::Particles);
        waitFeatures(w);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.gif"));
        AnimationOptions o;
        o.format = QStringLiteral("gif");
        o.seconds = 1;
        o.fps = 20;
        o.scale = 1;
        int calls = 0;
        QString error;
        QVERIFY2(renderAnimation(w, path, o, [&calls](int done, int total) {
                     ++calls;
                     return done <= total;
                 }, &error),
                 qPrintable(error));
        QCOMPARE(calls, 20);
        QImageReader r(path);
        QCOMPARE(r.imageCount(), 20);
        const QImage first = r.read();
        QCOMPARE(first.width() % 2, 0);
        QCOMPARE(first.width(), figurePixelsW(w, 1, true) - figurePixelsW(w, 1, true) % 2);
        // the particles move: frame 1 and frame 10 differ inside the plot area
        for (int i = 0; i < 8; ++i)
            r.read();
        const QImage tenth = r.read();
        QVERIFY(!tenth.isNull());
        QVERIFY(first.convertToFormat(QImage::Format_RGB32) != tenth.convertToFormat(QImage::Format_RGB32));
        QVERIFY(!w.exporting());                 // (the live animation goes on)
    }

    void mp4OfThePulses() {
        if (findFfmpeg().isEmpty())
            QSKIP("no ffmpeg here");
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        w.setAnimMode(plot::PlotWidget::AnimMode::Pulses);
        waitFeatures(w);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.mp4"));
        AnimationOptions o;
        o.format = QStringLiteral("mp4");
        o.seconds = 1;
        o.fps = 24;
        o.scale = 2;
        QString error;
        QVERIFY2(renderAnimation(w, path, o, {}, &error), qPrintable(error));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.read(8).mid(4), QByteArray("ftyp"));
        // ffmpeg reads it back: 24 frames of the figure's size
        QProcess ff;
        ff.start(findFfmpeg(), {QStringLiteral("-i"), path, QStringLiteral("-f"), QStringLiteral("null"), QStringLiteral("-")});
        QVERIFY(ff.waitForFinished(60000));
        const QString log = QString::fromUtf8(ff.readAllStandardError());
        QCOMPARE(ff.exitCode(), 0);
        QVERIFY2(log.contains(QStringLiteral("frame=   24")) || log.contains(QStringLiteral("frame=24")), qPrintable(log.right(400)));
        const int W = figurePixelsW(w, 2, true), H = figurePixelsH(w, 2, true);
        QVERIFY2(log.contains(QStringLiteral("%1x%2").arg(W - W % 2).arg(H - H % 2)), qPrintable(log.left(1200)));
    }

    void animationCancelRemovesTheFile() {
        plot::PlotWidget w;
        setUp(w, preset(LIFTING));
        w.setAnimMode(plot::PlotWidget::AnimMode::Particles);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("c.gif"));
        AnimationOptions o;
        o.format = QStringLiteral("gif");
        o.fps = 20;
        o.scale = 1;
        QString error;
        QVERIFY(!renderAnimation(w, path, o, [](int done, int) { return done < 3; }, &error));
        QCOMPARE(error, QStringLiteral("cancelled"));
        QVERIFY(!QFile::exists(path));
        // a still plot: nothing to record
        w.setAnimMode(plot::PlotWidget::AnimMode::Static);
        QVERIFY(!renderAnimation(w, path, o, {}, &error));
        QVERIFY(error.contains(QStringLiteral("Particles")));
        QVERIFY(!QFile::exists(path));
    }

    void ffmpegIsFound() {
        // FLOWY_FFMPEG first; a missing one there: the next place
        const QString before = qEnvironmentVariable("FLOWY_FFMPEG");
        qputenv("FLOWY_FFMPEG", "/no/such/ffmpeg");
        const QString found = findFfmpeg();
        QVERIFY(found != QLatin1String("/no/such/ffmpeg"));
        if (!found.isEmpty()) {
            qputenv("FLOWY_FFMPEG", found.toUtf8());
            QCOMPARE(findFfmpeg(), found);
        }
        if (before.isEmpty())
            qunsetenv("FLOWY_FFMPEG");
        else
            qputenv("FLOWY_FFMPEG", before.toUtf8());
    }

    // ------------------------------------------------------------------------------------------------ the window
    void exportFromTheWindow() {
        MainWindow w(QStringLiteral("light"));
        w.questions.saveChanges = [] { return QStringLiteral("discard"); };
        w.resize(1400, 860);
        w.show();
        w.openScene(presetPath(LIFTING));
        QTest::qWait(200);
        waitFeatures(*w.plot());
        QTemporaryDir dir;
        QStringList asked;
        w.questions.exportOptions = [](QDialog &) { return true; };   // the dialogs' defaults
        QString target = dir.filePath(QStringLiteral("menu_fig"));
        w.questions.exportPath = [&](const QString &suggested, const QString &) {
            asked << suggested;
            return target;
        };
        QVERIFY(w.exportFigure());
        QVERIFY(QFile::exists(target + QStringLiteral(".png")));
        QVERIFY2(asked.last().endsWith(QString::fromStdString(w.scene()->title) + QStringLiteral(".png")),
                 qPrintable(asked.last()));      // a preset opens unsaved: its title
        QVERIFY(w.statusMessage().contains(QStringLiteral("menu_fig.png")));
        // the next suggestion: the folder used last
        target = dir.filePath(QStringLiteral("menu_data.csv"));
        QVERIFY(w.exportData());
        QVERIFY(asked.last().startsWith(dir.path()));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("menu_data_elements.csv"))));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("menu_data_stagnation.csv"))));
        // options remembered: SVG next time, the resolution row off
        w.questions.exportOptions = [](QDialog &d) {
            static_cast<ExportFigureDialog &>(d).setFormat(QStringLiteral("svg"));
            return true;
        };
        target = dir.filePath(QStringLiteral("x.svg"));
        QVERIFY(w.exportFigure());
        ExportFigureDialog again(*w.plot(), QJsonDocument::fromJson(appSettings().value(QStringLiteral("export/figure"))
                                                                        .toString().toUtf8()).object());
        QCOMPARE(again.options().format, QStringLiteral("svg"));
        QVERIFY(again.sizeText().contains(QStringLiteral("vector")));
        // cancelled: nothing
        w.questions.exportOptions = [](QDialog &) { return false; };
        QVERIFY(!w.exportFigure() && !w.exportData() && !w.exportAnimation());
        // the menus
        bool menu = false;
        for (QAction *b : w.findChildren<QAction *>())
            if (b->text().startsWith(QStringLiteral("Export figure")))
                menu = b->isEnabled() && b->shortcut().toString() == QLatin1String("Ctrl+E");
        QVERIFY(menu);
        const QMenu *bar = w.findChild<CanvasBar *>()->exportMenu();
        QCOMPARE(bar->actions().size(), 3);
        QVERIFY(w.findChild<CanvasBar *>()->exportButton()->isEnabled());
    }

    void animationFromTheWindow() {
        MainWindow w(QStringLiteral("light"));
        w.questions.saveChanges = [] { return QStringLiteral("discard"); };
        w.resize(1400, 860);
        w.show();
        w.openScene(presetPath(LIFTING));
        QTest::qWait(200);
        QTemporaryDir dir;
        w.questions.exportOptions = [](QDialog &d) {
            auto &a = static_cast<ExportAnimationDialog &>(d);
            a.setFormat(QStringLiteral("gif"));
            a.setSeconds(1);
            a.setFps(20);
            a.setScale(1);
            return true;
        };
        w.questions.exportPath = [&](const QString &, const QString &) { return dir.filePath(QStringLiteral("a")); };
        QVERIFY(w.viewMode() == QLatin1String("static"));
        QVERIFY(w.exportAnimation());
        QCOMPARE(w.viewMode(), QStringLiteral("particles"));   // the plot switched to the animation and stays
        QCOMPARE(QImageReader(dir.filePath(QStringLiteral("a.gif"))).imageCount(), 20);
        // remembered: the format and its own frame rate
        const QJsonObject saved = QJsonDocument::fromJson(appSettings().value(QStringLiteral("export/animation"))
                                                              .toString().toUtf8()).object();
        QCOMPARE(saved.value(QStringLiteral("format")).toString(), QStringLiteral("gif"));
        QCOMPARE(saved.value(QStringLiteral("gif")).toObject().value(QStringLiteral("fps")).toInt(), 20);
        ExportAnimationDialog again(*w.plot(), true, QStringLiteral("pulses"), saved);
        QCOMPARE(again.view(), QStringLiteral("pulses"));     // (animated: the plot's own animation)
        QCOMPARE(again.options().format, QStringLiteral("gif"));
        QCOMPARE(again.options().fps, 20);
        QVERIFY(again.infoText().contains(QStringLiteral("20 frames")));
    }

    void surfaceCsvFromThePanel() {
        MainWindow w(QStringLiteral("light"));
        w.questions.saveChanges = [] { return QStringLiteral("discard"); };
        w.resize(1400, 860);
        w.show();
        w.openScene(presetPath(LIFTING));
        QTemporaryDir dir;
        w.questions.exportPath = [&](const QString &suggested, const QString &) {
            return suggested.endsWith(QStringLiteral("_surface_cp.csv")) ? dir.filePath(QStringLiteral("cp.csv"))
                                                                         : QString();
        };
        QVERIFY(w.exportSurface());
        const auto rows = readCsv(dir.filePath(QStringLiteral("cp.csv")));
        QVERIFY(rows.size() > 100);
        QCOMPARE(rows[0][0], QStringLiteral("surface"));
        QCOMPARE(rows[1][0], QStringLiteral("Body 1"));
    }

    // ------------------------------------------------------------------------------------------------ command line
    void commandLineArguments() {
        auto layers = parseLayers(QStringLiteral("+bodies,-markers"));
        QVERIFY(layers[QStringLiteral("bodies")] && !layers[QStringLiteral("markers")] && layers[QStringLiteral("streamlines")]);
        layers = parseLayers(QStringLiteral("streamlines,bodies"));
        QVERIFY(layers[QStringLiteral("bodies")] && layers[QStringLiteral("streamlines")] && !layers[QStringLiteral("grid")]);
        layers = parseLayers(QString());
        QVERIFY(layers[QStringLiteral("grid")] && !layers[QStringLiteral("bodies")]);
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, parseLayers(QStringLiteral("+bodies,grid")));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, parseLayers(QStringLiteral("nonsense")));
        QCOMPARE(parseTables(QStringLiteral("all")).size(), 5);
        QCOMPARE(parseTables(QStringLiteral("field, elements")),
                 (QStringList{QStringLiteral("field"), QStringLiteral("elements")}));
        QVERIFY_THROWS_EXCEPTION(std::invalid_argument, parseTables(QStringLiteral("tables")));
    }

    void commandLineExport() {
        QTemporaryDir dir;
        CliExport a;
        a.scene = presetPath(LIFTING);
        a.figure = dir.filePath(QStringLiteral("f.png"));
        a.data = dir.filePath(QStringLiteral("d.csv"));
        a.tables = QStringLiteral("elements,stagnation");
        a.layers = QStringLiteral("+bodies");
        a.width = 600;
        a.scale = 1;
        QStringList log;
        QCOMPARE(runCliExport(a, [&log](const QString &l) { log << l; }), 0);
        QVERIFY2(log.first().contains(QStringLiteral("3 elements")) && log.first().contains(QStringLiteral("2 stagnation")),
                 qPrintable(log.join(QLatin1Char('\n'))));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("d_elements.csv"))));
        QVERIFY(QFile::exists(dir.filePath(QStringLiteral("d_stagnation.csv"))));
        const QImage img(a.figure);
        QVERIFY(img.width() > 600 && img.width() < 800);   // (600 px of plot area + the axes on both sides)
        QCOMPARE(corner(a.figure).name(), QStringLiteral("#ffffff"));   // (white by default, as 1.x)
        // wrong arguments: exit code 2 and the reason
        a.figure = dir.filePath(QStringLiteral("f.bmp"));
        log.clear();
        QCOMPARE(runCliExport(a, [&log](const QString &l) { log << l; }), 2);
        QVERIFY(log.join(QString()).contains(QStringLiteral(".png")));
        a.figure.clear();
        a.scene = dir.filePath(QStringLiteral("missing.pflow"));
        QCOMPARE(runCliExport(a, [](const QString &) {}), 2);
    }
};

QTEST_MAIN(TestExport)
#include "test_export.moc"
