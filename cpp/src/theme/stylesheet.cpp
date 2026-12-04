#include "theme/stylesheet.h"

#include "theme/theme.h"

#include <QDir>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QStandardPaths>

#include <algorithm>

namespace flowy {

QString chevronFile(const Theme &t) {
    // the SVG: viewBox 12 × 8, path M1.5 1.8 L6 6.2 l4.5 −4.4, stroke 1.6, square caps, the theme's chevron colour
    const QString dir = QDir::temp().filePath(QStringLiteral("flowy-icons"));
    QDir().mkpath(dir);
    const QColor ink = t.name() == QLatin1String("dark") ? parseColor(QStringLiteral("#EDE3D2"))
                                                         : parseColor(QStringLiteral("#211A12"));
    const QString base = QDir(dir).filePath(QStringLiteral("chevron_%1").arg(t.name()));
    for (int scale : {1, 2}) {
        QImage img(12 * scale, 8 * scale, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(scale, scale);
        QPainterPath path(QPointF(1.5, 1.8));
        path.lineTo(6.0, 6.2);
        path.lineTo(10.5, 1.8);
        p.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        p.drawPath(path);
        p.end();
        img.save(base + (scale == 2 ? QStringLiteral("@2x.png") : QStringLiteral(".png")));
    }
    return QDir::fromNativeSeparators(base + QStringLiteral(".png"));
}

QString buildStyleSheet(const Theme &t) {
    const QString mono = firstFamily("mono"), head = firstFamily("heading");
    QString s = QStringLiteral(R"(
    QMainWindow, QDialog { background: @window_bg; color: @text; }
    QWidget { color: @text; }
    QMainWindow::separator { width: 4px; height: 4px; background: transparent; }

    QMenuBar#RulerMenu { background: transparent; border: none; padding: 0; spacing: 2px; }
    QMenuBar#RulerMenu::item { color: @ruler_text; padding: 5px 12px; margin-top: 2px; background: transparent; }
    QMenuBar#RulerMenu::item:selected, QMenuBar#RulerMenu::item:pressed { background: @accent_soft; color: @text; }
    QMenu { background: @panel_bg; border: 1px solid @border; padding: 4px; }
    QMenu::item { padding: 6px 26px 6px 22px; }
    QMenu::item:selected { background: @accent_soft; color: @text; }
    QMenu::item:disabled { color: @text_disabled; }
    QMenu::separator { height: 1px; background: @border_soft; margin: 4px 8px; }
    QLabel#PlankTitle { color: @plank_text; }
    QLabel#PlankMuted { color: @plank_text_muted; font-family: "%MONO%"; }
    QCheckBox#PlankGpu { color: @plank_text; spacing: 7px; }
    QCheckBox#PlankGpu::indicator { width: 11px; height: 11px; border: 2px solid @plank_text; background: transparent; }
    QCheckBox#PlankGpu::indicator:checked { background: @plank_text; }
    QCheckBox#PlankGpu::indicator:hover { background: @plank_edge; }
    QCheckBox#PlankGpu::indicator:checked:hover { background: @plank_text; }
    QCheckBox#PlankGpu:disabled { color: @plank_edge; }
    QCheckBox#PlankGpu::indicator:disabled { border-color: @plank_edge; }
    QToolButton#PlankGpuMore { color: @plank_text; background: transparent; border: none; padding: 0px 5px; }
    QToolButton#PlankGpuMore:hover, QToolButton#PlankGpuMore:checked { background: @plank_edge; color: @panel_bg; }
    QLabel#RulerScale { color: @ruler_text; font-family: "%MONO%"; }

    QWidget#ElementPalette QToolButton { padding: 6px 0 5px 0; border: 1px solid transparent; color: @text;
        background: transparent; }
    QWidget#ElementPalette QToolButton:hover { background: @panel_header; border-color: @border; }
    QWidget#ElementPalette QToolButton:pressed { background: @accent_soft; }
    QWidget#ElementPalette QToolButton:disabled { color: @text_disabled; }
    QWidget#PaletteRule { background: @border_soft; }
    QLabel#ToolbarHeading { color: @text; }

    QWidget#CanvasBar { background: @panel_bg; border-bottom: 1px solid @ink; }
    QWidget#CanvasBar QToolButton { border: 1px solid @border; padding: 4px 10px; background: @panel_bg; color: @text; }
    QWidget#CanvasBar QToolButton:hover { background: @accent_soft; }
    QWidget#CanvasBar QToolButton:checked { background: @toggle_on_bg; color: @toggle_on_text; border-color: @toggle_on_bg; }
    QWidget#CanvasBar QToolButton:disabled { color: @text_disabled; border-color: @border_soft; }
    QWidget#CanvasBar QToolButton::menu-indicator { image: none; width: 0px; }
    QWidget#CanvasBar QToolButton#Export { color: @accent; border-color: @accent; }
    QWidget#CanvasBar QToolButton#Export:disabled { color: @text_disabled; border-color: @border_soft; }
    QWidget#TitleBlock { background: @panel_bg; border-top: 1px solid @ink; }
    QWidget#TitleCell { border-right: 1px solid @ink; }
    QWidget#TitleCellLast { border: none; }
    QLabel#TitleKey { color: @text_muted; font-family: "%MONO%"; font-size: 7.5pt; }
    QLabel#TitleValue { color: @text; font-family: "%MONO%"; font-size: 9pt; }

    QDockWidget { titlebar-close-icon: none; color: @text; }
    QWidget#DockBody { background: @panel_bg; }
    QLabel#PanelHeading { color: @text; }
    QLabel#PanelNote { color: @text_muted; font-family: "%MONO%"; font-size: 8pt; }

    QTreeWidget { background: @panel_bg; border: none; outline: none; }
    QTreeWidget::item { padding: 5px 2px; border-bottom: 1px solid @border_soft; }
    QTreeWidget::item:selected { background: @accent_soft; color: @text; }
    QTreeWidget::item:hover { background: @panel_header; }
    QHeaderView::section { background: @panel_bg; border: none; border-bottom: 1px solid @border_soft; padding: 4px;
        color: @text_muted; font-family: "%MONO%"; font-size: 8pt; }

    QGroupBox { border: none; border-top: 1px solid @border_soft; margin-top: 18px; padding: 12px 2px 4px 2px;
        background: transparent; font-family: "%HEAD%"; font-weight: 700; font-size: 10pt; }
    QGroupBox::title { subcontrol-origin: margin; left: 0px; padding: 0 0; color: @text; }

    QPushButton { border: 1px solid @border; padding: 5px 12px; background: @panel_bg; color: @text; }
    QPushButton:hover { background: @accent_soft; }
    QPushButton:disabled { color: @text_disabled; border-color: @border_soft; }
    QPushButton#Primary { background: @accent_strong; color: @accent_text; border: 1px solid @ink; font-weight: 600; }
    QPushButton#Primary:hover { background: @accent_hover; }
    QPushButton#Danger { color: @danger; }
    QPushButton#Danger:disabled { color: @text_disabled; }
    QPushButton#DangerPrimary { background: @danger; color: #FFFFFF; border-color: @danger; font-weight: 600; }
    QLabel#IssueBox { padding: 6px 8px; border: 1px solid @border_soft; background: @window_bg; }
    QLabel#ErrorBanner { padding: 6px 12px; color: #FFFFFF; background: @danger; font-weight: 600; }

    QLineEdit, QDoubleSpinBox, QSpinBox { border: none; border-bottom: 1px solid @border; padding: 3px 4px;
        background: transparent; font-family: "%MONO%"; selection-background-color: @accent_soft;
        selection-color: @text; }
    QComboBox { border: none; border-bottom: 1px solid @border; padding: 3px 4px; background: transparent;
        font-family: "%MONO%"; combobox-popup: 0; }
    QComboBox:hover { background: @panel_header; }
    QComboBox::drop-down { border: none; width: 20px; subcontrol-origin: padding; subcontrol-position: center right; }
    QComboBox::down-arrow { image: url("%CHEVRON%"); width: 11px; height: 7px; }
    QComboBox::down-arrow:on { top: 1px; }
    QDialog QLineEdit, QDialog QDoubleSpinBox, QDialog QSpinBox { background: @panel_bg; }
    QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { width: 0px; border: none; }
    QDoubleSpinBox:focus, QSpinBox:focus, QLineEdit:focus { border-bottom: 2px solid @accent; }
    QComboBox:focus, QComboBox:on { border-bottom: 2px solid @accent; }
    QComboBox QAbstractItemView { background: @panel_bg; border: 1px solid @border; outline: none; padding: 3px;
        selection-background-color: @accent_soft; selection-color: @text; font-family: "%MONO%"; }
    QComboBox QAbstractItemView::item { padding: 5px 8px; min-height: 18px; color: @text; }
    QComboBox QAbstractItemView::item:selected, QComboBox QAbstractItemView::item:hover { background: @accent_soft;
        color: @text; }

    QCheckBox { spacing: 9px; }
    QCheckBox::indicator, QTreeWidget::indicator { width: 13px; height: 13px; border: 1px solid @border;
        background: @panel_bg; }
    QCheckBox::indicator:checked, QTreeWidget::indicator:checked { background: @accent_strong; border: 1px solid @ink; }
    QCheckBox::indicator:disabled { border-color: @border_soft; }
    QCheckBox:disabled { color: @text_disabled; }

    QSlider { min-height: 20px; }
    QSlider::groove:horizontal { height: 4px; margin: 0; background: transparent; border: none; }
    QSlider::sub-page:horizontal { height: 4px; background: @accent; border: none; }
    QSlider::add-page:horizontal { height: 4px; background: @border_inner; border: none; }
    QSlider::handle:horizontal { background: @accent_strong; border: 1px solid @ink; width: 10px; height: 10px;
        margin: -4px 0; }
    QSlider::sub-page:horizontal:disabled { background: @border_soft; }
    QSlider::handle:horizontal:disabled { background: @border_soft; border-color: @border_soft; }

    QRadioButton { spacing: 8px; }
    QRadioButton::indicator { width: 12px; height: 12px; border-radius: 8px; border: 2px solid @text_muted;
        background: @panel_bg; }
    QRadioButton::indicator:hover { border-color: @accent; }
    QRadioButton::indicator:checked { background: @accent_strong; border: 2px solid @ink; }

    QScrollArea { border: none; background: transparent; }
    QScrollBar:vertical { width: 8px; background: transparent; margin: 0; }
    QScrollBar:horizontal { height: 8px; background: transparent; margin: 0; }
    QScrollBar::handle:vertical { background: @border_inner; min-height: 30px; }
    QScrollBar::handle:horizontal { background: @border_inner; min-width: 30px; }
    QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
    QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
    QStatusBar { background: @status_bg; border-top: 1px solid @border; color: @text; font-family: "%MONO%";
        font-size: 9pt; }
    QStatusBar::item { border: none; }
    QStatusBar QLabel { padding: 0 10px; font-family: "%MONO%"; font-size: 9pt; }
    QLabel#Muted { color: @text_muted; }
    QLabel#LayerNote { color: @text_muted; font-size: 8.5pt; margin-left: 22px; }
    QLabel#DialogTitle { font-size: 13pt; font-weight: 600; }
    QLabel#ProbeLabel { font-family: "%MONO%"; }
    QToolTip { background: @panel_bg; color: @text; border: 1px solid @border; padding: 4px; }
    )");
    // @key → the colour (longest keys first: "@text_muted" before "@text")
    QStringList keys = t.keys();
    std::sort(keys.begin(), keys.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    for (const QString &k : keys)
        s.replace(QLatin1Char('@') + k, t.value(k));
    s.replace(QStringLiteral("%MONO%"), mono);
    s.replace(QStringLiteral("%HEAD%"), head);
    s.replace(QStringLiteral("%CHEVRON%"), chevronFile(t));
    return s;
}

}  // namespace flowy
