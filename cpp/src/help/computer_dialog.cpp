#include "help/computer_dialog.h"

#include "chrome/window_chrome.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace flowy::help {

ComputerDialog::ComputerDialog(const hardware::Facts &facts, const QString &drawing, QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("Your computer"));
    setMinimumWidth(580);
    checkAgain = [] { return hardware::detect(); };
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(20, 18, 20, 16);
    lay->setSpacing(12);
    auto *title = new QLabel(QStringLiteral("Your computer"));
    title->setObjectName(QStringLiteral("DialogTitle"));
    lay->addWidget(title);
    text_ = new QLabel();
    text_->setTextFormat(Qt::RichText);
    text_->setWordWrap(true);
    text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(text_);
    auto *row = new QHBoxLayout();
    strong_ = new QPushButton(QStringLiteral("Ask Windows for the strong card"));
    strong_->setToolTip(QStringLiteral("The setting of Windows Settings → Display → Graphics for this program: "
                                       "\"High performance\" (from the next start)"));
    connect(strong_, &QPushButton::clicked, this, [this] {
        QString message;
        hardware::askWindowsForStrongCard(&message);
        text_->setText(text_->text() + QStringLiteral("<p><b>%1</b></p>").arg(message.toHtmlEscaped()));
        strong_->setEnabled(false);
    });
    row->addWidget(strong_);
    row->addStretch(1);
    again_ = new QPushButton(QStringLiteral("Check again"));
    again_->setToolTip(QStringLiteral("Find the processor, graphics cards and screens again"));
    connect(again_, &QPushButton::clicked, this, [this] {
        again_->setEnabled(false);
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const hardware::Facts f = checkAgain();
        QApplication::restoreOverrideCursor();
        again_->setEnabled(true);
        setFacts(f, drawing_);
        emit factsChanged(f);
    });
    auto *close = new QPushButton(QStringLiteral("Close"));
    close->setDefault(true);
    makePrimary(close);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    for (QPushButton *b : {strong_, again_, close})
        b->setCursor(Qt::PointingHandCursor);
    row->addWidget(again_);
    row->addWidget(close);
    lay->addLayout(row);
    setFacts(facts, drawing);
}

void ComputerDialog::setFacts(const hardware::Facts &f, const QString &drawing) {
    facts_ = f;
    drawing_ = drawing;
    QString rows;
    for (const QString &line : hardware::summaryLines(f))
        rows += QStringLiteral("<li>%1</li>").arg(line.toHtmlEscaped());
    QString html = QStringLiteral("<p>What the program found (checked %1):</p><ul>%2</ul><p><b>%3</b></p>")
                       .arg(f.date.toHtmlEscaped(), rows, drawing.toHtmlEscaped());
    if (f.gl.ok && f.gl.software)
        html += QStringLiteral("<p>OpenGL runs without a graphics card here (%1): the plot is drawn, but slower than on "
                               "a graphics card.</p>")
                    .arg(f.gl.renderer.toHtmlEscaped());
    const hardware::Adapter *strong = hardware::strongerThanOpenGl(f);
#ifdef Q_OS_WIN
    strong_->setVisible(strong != nullptr);
#else
    strong_->setVisible(false);
#endif
    if (strong)
        html += QStringLiteral("<p><b>Note:</b> this computer also has <b>%1</b>, but OpenGL runs on %2. The program "
                               "asks for the strong card when it starts; if Windows still gives it the other one, press "
                               "<i>Ask Windows for the strong card</i> (or Windows Settings → Display → Graphics → %3 → "
                               "High performance) and start the program again.</p>")
                    .arg(strong->name.toHtmlEscaped(), f.gl.renderer.toHtmlEscaped(),
                         QApplication::applicationName().toHtmlEscaped());
    text_->setText(html);
}

QString ComputerDialog::text() const { return text_->text(); }

}  // namespace flowy::help
