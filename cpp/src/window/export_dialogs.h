// export_dialogs.h — the option dialogs of File → Export figure…, Export animation… and Export data (CSV)…
// (1.x app/export/dialogs.py). Each starts from the options chosen last time (a JSON object, QSettings "export/*").
#pragma once

#include "export/figure.h"

#include <QDialog>
#include <QJsonObject>
#include <QMap>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QSpinBox;
class QWidget;

namespace flowy::plot {
class PlotWidget;
}

namespace flowy {

QString backgroundKey(exporting::Background b);              // paper, white, transparent
exporting::Background backgroundFromKey(const QString &key);

class ExportFigureDialog : public QDialog {
    Q_OBJECT
public:
    ExportFigureDialog(const plot::PlotWidget &plot, const QJsonObject &saved, QWidget *parent = nullptr);
    exporting::FigureOptions options() const;
    QJsonObject json() const;                    // what is remembered
    void setFormat(const QString &fmt);
    QString sizeText() const;                    // "→ 2400 × 1500 px" (tests)

private:
    QString fmt() const;
    void update();
    const plot::PlotWidget &plot_;
    QMap<QString, QRadioButton *> formats_;
    QComboBox *scale_ = nullptr, *background_ = nullptr;
    QLabel *size_ = nullptr;
    QWidget *resRow_ = nullptr;
    QCheckBox *mirror_ = nullptr, *mirrorNumbers_ = nullptr, *light_ = nullptr;
};

class ExportAnimationDialog : public QDialog {
    Q_OBJECT
public:
    ExportAnimationDialog(const plot::PlotWidget &plot, bool animated, const QString &viewMode, const QJsonObject &saved,
                          QWidget *parent = nullptr);
    exporting::AnimationOptions options() const;
    QString view() const;                        // particles, pulses
    QJsonObject json() const;                    // what is remembered (the last fps / scale of each format too)
    void setFormat(const QString &fmt);
    void setSeconds(int s);
    void setFps(int fps);
    void setScale(double k);
    QString infoText() const;
    bool canExport() const;

private:
    QString fmt() const;
    void fillFormatChoices();
    void update();
    const plot::PlotWidget &plot_;
    QJsonObject saved_;
    QMap<QString, QRadioButton *> formats_;
    QComboBox *view_ = nullptr, *duration_ = nullptr, *fps_ = nullptr, *scale_ = nullptr, *background_ = nullptr;
    QLabel *size_ = nullptr, *info_ = nullptr;
    QCheckBox *mirror_ = nullptr, *mirrorNumbers_ = nullptr, *light_ = nullptr;
    QPushButton *ok_ = nullptr;
};

class ExportDataDialog : public QDialog {
    Q_OBJECT
public:
    explicit ExportDataDialog(const QJsonObject &saved, QWidget *parent = nullptr);
    QStringList datasets() const;
    int grid() const;
    QChar separator() const;
    QJsonObject json() const;
    void setDatasets(const QStringList &keys);

private:
    void update();
    QMap<QString, QCheckBox *> boxes_;
    QSpinBox *grid_ = nullptr;
    QComboBox *separator_ = nullptr;
    QPushButton *ok_ = nullptr;
};

}  // namespace flowy
