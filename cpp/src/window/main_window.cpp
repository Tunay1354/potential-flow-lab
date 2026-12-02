#include "window/main_window.h"

#include "app_info.h"
#include "chrome/header.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "physics/validation.h"
#include "render/gl_test_view.h"
#include "system_info.h"
#include "theme/theme.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QStatusBar>
#include <QTextDocument>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>   // (before dwmapi.h)
#include <dwmapi.h>
#endif

namespace flowy {

// Drafting paper behind everything: the window colour with a faint 24 px grid.
class PaperArea : public QWidget {
public:
    using QWidget::QWidget;
    void setTheme(const Theme *t) {
        theme_ = t;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        if (!theme_)
            return;
        QPainter p(this);
        p.fillRect(rect(), theme_->color("window_bg"));
        p.setPen(QPen(theme_->color("paper_grid"), 1));
        const int step = int(layoutValue("paper_grid_px"));
        for (int x = 0; x < width(); x += step)
            p.drawLine(x, 0, x, height());
        for (int y = 0; y < height(); y += step)
            p.drawLine(0, y, width(), y);
    }

private:
    const Theme *theme_ = nullptr;
};

MainWindow::MainWindow(const QString &themeName, QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("%1 %2").arg(QString::fromUtf8(app_info::APP_NAME),
                                               QString::fromUtf8(app_info::APP_VERSION)));
    resize(1400, 860);
    paper_ = new PaperArea(this);
    setCentralWidget(paper_);
    auto *lay = new QVBoxLayout(paper_);
    lay->setContentsMargins(0, 0, 0, int(layoutValue("gap")));
    lay->setSpacing(0);
    header_ = new HeaderBar(paper_);
    lay->addWidget(header_);

    // the engine room card
    card_ = new QWidget(paper_);
    card_->setObjectName(QStringLiteral("Card"));
    card_->setAttribute(Qt::WA_StyledBackground);
    card_->setMaximumWidth(1400);
    auto *cardLay = new QVBoxLayout(card_);
    cardLay->setContentsMargins(22, 16, 22, 18);
    cardLay->setSpacing(10);
    cardTitle_ = new QLabel(QStringLiteral("Engine room — %1").arg(QString::fromUtf8(app_info::STAGE)), card_);
    cardTitle_->setFont(makeFont("heading", fontSize("heading_size_pt") + 2, QFont::Bold, true, 118));
    info_ = new QLabel(card_);
    info_->setFont(makeFont("mono", fontSize("mono_size_pt")));
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    glView_ = new GlTestView(card_);
    glView_->setMinimumSize(640, 300);
    glView_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    live_ = new QLabel(QStringLiteral("starting the graphics card …"), card_);
    live_->setFont(makeFont("mono", fontSize("mono_size_pt") + 0.5, QFont::Medium));
    scene_ = new QLabel(card_);                        // the opened scene (V2-03): elements and the scene check
    scene_->setFont(makeFont("mono", fontSize("mono_size_pt") - 0.5));
    scene_->setTextFormat(Qt::RichText);
    scene_->setWordWrap(true);
    scene_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    scene_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *sceneScroll = new QScrollArea(card_);         // (a scene with many elements scrolls)
    sceneScroll->setWidget(scene_);
    sceneScroll->setWidgetResizable(true);
    sceneScroll->setFrameShape(QFrame::NoFrame);
    sceneScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sceneScroll->setFixedWidth(400);
    sceneScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    auto *middle = new QHBoxLayout;
    middle->setSpacing(16);
    middle->addWidget(glView_, 1);
    middle->addWidget(sceneScroll);
    cardLay->addWidget(cardTitle_);
    cardLay->addWidget(info_);
    cardLay->addLayout(middle, 1);
    cardLay->addWidget(live_);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(int(layoutValue("gap")), 0, int(layoutValue("gap")), 0);
    row->addStretch(1);
    row->addWidget(card_, 100);
    row->addStretch(1);
    lay->addLayout(row, 1);

    status_ = new QLabel(QStringLiteral("%1 %2 · C++ · %3")
                             .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                                  QString::fromUtf8(app_info::STAGE)));
    status_->setFont(makeFont("mono", 9));
    statusBar()->addWidget(status_, 1);

    connect(glView_, &GlTestView::gpuReady, this, &MainWindow::onGpuReady);
    liveTimer_ = new QTimer(this);
    liveTimer_->setInterval(250);
    connect(liveTimer_, &QTimer::timeout, this, &MainWindow::refreshLive);
    liveTimer_->start();

    compareLine_ = QString::fromStdString(dev::compareWith1x().oneLine());   // (a few ms)
    buildMenus();
    applyTheme(Theme::byName(themeName));
}

MainWindow::~MainWindow() = default;

void MainWindow::openScene(const QString &path) {
    try {
        sceneDoc_ = std::make_unique<model::SceneDocument>(
            model::loadScene(std::filesystem::path(path.toStdU16String())));
        sceneDocPath_ = path;
    } catch (const model::SceneFileError &e) {
        QMessageBox::warning(this, QStringLiteral("Open"), QString::fromUtf8(e.what()));
        return;
    }
    showScene();
}

void MainWindow::showScene() {
    if (!theme_)
        return;
    if (!sceneDoc_) {
        scene_->setText(QStringLiteral("<b>SCENE</b><br><span style='color:%1'>File → Open… a .pflow scene (a "
                                       "preset or your own): its elements and the scene check are listed here, "
                                       "computed by the C++ physics. Drawing it comes with V2-05.</span>")
                            .arg(theme_->value("text_muted")));
        return;
    }
    const model::SceneDocument &d = *sceneDoc_;
    QString html = QStringLiteral("<b>SCENE</b> &nbsp;%1<br><span style='color:%2'>%3</span><br><br>")
                       .arg(QString::fromStdString(d.title).toHtmlEscaped(), theme_->value("text_muted"),
                            QFileInfo(sceneDocPath_).fileName().toHtmlEscaped());
    for (size_t k = 0; k < d.elements.size(); ++k) {
        const physics::Element &e = d.elements[k];
        html += QStringLiteral("<span style='color:%1'>[%2] %3</span><br>&nbsp;&nbsp;%4<br>")
                    .arg(e.enabled ? theme_->value("text") : theme_->value("text_disabled"))
                    .arg(k + 1)
                    .arg(QString::fromUtf8(e.info().name).toHtmlEscaped(),
                         QString::fromStdString(physics::summary(e)).toHtmlEscaped());
    }
    const auto issues = physics::checkScene(d.elements);
    html += QStringLiteral("<br><b>SCENE CHECK</b><br>");
    if (issues.empty())
        html += QStringLiteral("OK: no errors, warnings or notes<br>");
    for (const auto &iss : issues) {
        const QString colour = iss.isError() ? theme_->value("danger") : theme_->value("text");
        html += QStringLiteral("<span style='color:%1'>%2%3: %4</span><br>")
                    .arg(colour, QString::fromLatin1(physics::severityName(iss.issue.severity)),
                         iss.index ? QStringLiteral(" [%1]").arg(*iss.index + 1) : QString(),
                         QString::fromStdString(iss.issue.message).toHtmlEscaped());
    }
    if (physics::imagesNeeded(d.elements))
        html += QStringLiteral("<br><span style='color:%1'>This scene needs wall images (V2-06): the C++ sum is "
                               "not complete for it yet.</span>")
                    .arg(theme_->value("text_muted"));
    if (!d.warnings.empty()) {
        html += QStringLiteral("<br><b>FILE</b><br>");
        for (const auto &w : d.warnings)
            html += QString::fromStdString(w).toHtmlEscaped() + QStringLiteral("<br>");
    }
    scene_->setText(html);
}

void MainWindow::buildMenus() {
    QMenuBar *bar = header_->menuBar();
    QMenu *file = bar->addMenu(QStringLiteral("File"));
    QAction *open = file->addAction(QStringLiteral("Open…"));
    open->setShortcut(QKeySequence::Open);
    connect(open, &QAction::triggered, this, [this] {
        const QString start = sceneDocPath_.isEmpty()
                                  ? QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets")
                                  : QFileInfo(sceneDocPath_).absolutePath();
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open a scene"), start,
                                                          QStringLiteral("Flowy scenes (*.pflow)"));
        if (!path.isEmpty())
            openScene(path);
    });
    QAction *saveAs = file->addAction(QStringLiteral("Save as…"));
    saveAs->setShortcut(QKeySequence::SaveAs);
    connect(saveAs, &QAction::triggered, this, [this] {
        if (!sceneDoc_) {
            QMessageBox::information(this, QStringLiteral("Save as"), QStringLiteral("Open a scene first."));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save the scene as"), sceneDocPath_,
                                                          QStringLiteral("Flowy scenes (*.pflow)"));
        if (path.isEmpty())
            return;
        try {
            model::saveScene(std::filesystem::path(path.toStdU16String()), *sceneDoc_);
            statusBar()->showMessage(QStringLiteral("Saved: %1").arg(QFileInfo(path).fileName()), 6000);
        } catch (const model::SceneFileError &e) {
            QMessageBox::warning(this, QStringLiteral("Save as"), QString::fromUtf8(e.what()));
        }
    });
    file->addSeparator();
    QAction *quit = file->addAction(QStringLiteral("Quit"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    QMenu *view = bar->addMenu(QStringLiteral("View"));
    themeGroup_ = new QActionGroup(this);
    for (const char *name : {"light", "dark"}) {
        QAction *a = view->addAction(QStringLiteral("%1 theme").arg(QString::fromLatin1(name).at(0).toUpper()
                                                                    + QString::fromLatin1(name + 1)));
        a->setCheckable(true);
        a->setData(QString::fromLatin1(name));
        themeGroup_->addAction(a);
        connect(a, &QAction::triggered, this, [this, a] { applyTheme(Theme::byName(a->data().toString())); });
    }

    QMenu *help = bar->addMenu(QStringLiteral("Help"));
    QAction *compare = help->addAction(QStringLiteral("Compare with 1.x…"));
    connect(compare, &QAction::triggered, this, [this] {
        const dev::Report r = dev::compareWith1x();
        compareLine_ = QString::fromStdString(r.oneLine());
        info_->setText(infoText());
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("Compare with 1.x"));
        box.setIcon(r.ok() ? QMessageBox::Information : QMessageBox::Warning);
        box.setText(r.ok() ? QStringLiteral("The C++ physics and scene files give the same results as 1.x.")
                           : QStringLiteral("Some results differ from 1.x:"));
        box.setInformativeText(QStringLiteral("<pre style='font-family: \"%1\"'>%2</pre>")
                                   .arg(makeFont("mono", 9).family(), QString::fromStdString(r.text()).toHtmlEscaped()));
        box.exec();
    });
    help->addSeparator();
    QAction *about = help->addAction(QStringLiteral("About %1").arg(QString::fromUtf8(app_info::APP_NAME)));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("About %1").arg(QString::fromUtf8(app_info::APP_NAME)),
                           QStringLiteral("<b>%1 %2</b><br>%3<br><br>The C++ rewrite of Flowy (2.0), being built "
                                          "package by package (ROADMAP_V2.md).<br>%4")
                               .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                                    QString::fromUtf8(app_info::APP_SUBTITLE), infoText().toHtmlEscaped()
                                                                                   .replace('\n', "<br>")));
    });
}

void MainWindow::applyTheme(const Theme &theme) {
    theme_ = &theme;
    paper_->setTheme(&theme);
    header_->applyTheme(theme);
    glView_->applyTheme(theme);
    card_->setStyleSheet(QStringLiteral("QWidget#Card { background: %1; border: 1px solid %2; }"
                                        "QWidget#Card QLabel { color: %3; background: transparent; }")
                             .arg(theme.value("panel_bg"), theme.value("ink"), theme.value("text")));
    statusBar()->setStyleSheet(QStringLiteral("QStatusBar { background: %1; border-top: 1px solid %2; color: %3; }"
                                              "QStatusBar::item { border: none; }"
                                              "QStatusBar QLabel { padding: 0 10px; color: %3; }")
                                   .arg(theme.value("status_bg"), theme.value("border"), theme.value("text")));
    for (QAction *a : themeGroup_->actions())
        a->setChecked(a->data().toString() == theme.name());
    info_->setText(infoText());
    showScene();
    refreshLive();
    colourTitleBar();
}

QString MainWindow::infoText() const {
    QStringList rows;
    rows << QStringLiteral("Program      %1 %2 (C++, %3 build, %4)")
                .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION), buildType(),
                     compilerName());
    rows << QStringLiteral("Qt           %1").arg(qtVersions());
    rows << QStringLiteral("Processor    %1 threads").arg(computeThreads());
    rows << QStringLiteral("Screen       %1").arg(screenSummary());
    rows << QStringLiteral("Graphics     %1").arg(gpuLine_.isEmpty() ? QStringLiteral("…") : gpuLine_);
    rows << QStringLiteral("Physics      %1").arg(compareLine_);
    return rows.join(QLatin1Char('\n'));
}

void MainWindow::onGpuReady(const GpuInfo &info) {
    gpuLine_ = info.ok ? QStringLiteral("%1 — OpenGL %2").arg(info.renderer, info.version)
                       : QStringLiteral("NO OpenGL 3.3: %1 (%2)").arg(info.renderer, info.error.left(120));
    info_->setText(infoText());
}

void MainWindow::refreshLive() {
    if (!theme_)
        return;
    const QScreen *s = screen();
    const double hz = s ? s->refreshRate() : 60.0;
    const double fps = glView_->fps();
    const QString colour = (fps >= 0.9 * hz) ? theme_->value("text") : theme_->value("danger");
    if (fps < 1.0) {
        live_->setText(QStringLiteral("starting the graphics card …"));
        return;
    }
    live_->setText(QStringLiteral("<span style='color:%1'><b>%2 fps</b></span> · worst frame %3 ms · screen %4 Hz"
                                  " — the view is redrawn per pixel as fast as the screen shows frames")
                       .arg(colour)
                       .arg(fps, 0, 'f', 0)
                       .arg(glView_->worstFrameMs(), 0, 'f', 1)
                       .arg(qRound(hz)));
}

void MainWindow::colourTitleBar() {
#ifdef Q_OS_WIN
    // Windows 11: the title bar in the plank's colours (caption 35, caption text 36, border 34)
    auto ref = [](const QColor &c) { return COLORREF(c.red() | (c.green() << 8) | (c.blue() << 16)); };
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    const std::pair<DWORD, const char *> attrs[] = {{35, "plank"}, {36, "plank_text"}, {34, "plank_edge"}};
    for (const auto &[attr, key] : attrs) {
        const COLORREF c = ref(theme_->color(key));
        DwmSetWindowAttribute(hwnd, attr, &c, sizeof(c));
    }
#endif
}

}  // namespace flowy
