#include "ProgressDialog.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace er {

ProgressDialog::ProgressDialog(QWidget* parent, const QString& title, const QString& headline, const QString& detail,
                               bool cancellable)
    : QDialog(parent), cancellable_(cancellable), title_(title) {
    setWindowTitle(title);
    setModal(true);
    setWindowModality(Qt::ApplicationModal);
    auto flags = Qt::Dialog | Qt::WindowTitleHint | Qt::WindowStaysOnTopHint;
    if (!cancellable) flags |= Qt::CustomizeWindowHint;
    setWindowFlags(flags);
    setFixedSize(440, cancellable ? 230 : 190);
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 22, 20, 16);
    auto* head = new QLabel(headline);
    head->setWordWrap(true);
    head->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 15px;"));
    auto* name = new QLabel(detail);
    name->setObjectName(QStringLiteral("muted"));
    name->setWordWrap(true);
    bar_ = new QProgressBar;
    bar_->setRange(0, 100);
    bar_->setValue(0);
    bar_->setTextVisible(true);
    bar_->setFormat(QStringLiteral("%p%"));
    label_ = new QLabel(QStringLiteral("Preparing…"));
    label_->setStyleSheet(QStringLiteral("color: #e8a04a;"));
    root->addWidget(head);
    root->addWidget(name);
    root->addWidget(bar_);
    root->addWidget(label_);
    if (cancellable) {
        auto* row = new QHBoxLayout;
        row->addStretch();
        auto* cancel = new QPushButton(QStringLiteral("Cancel"));
        cancel->setFixedSize(100, 28);
        connect(cancel, &QPushButton::clicked, this, [this] {
            if (cancelSent_) return;
            cancelSent_ = true;
            label_->setText(QStringLiteral("Cancelling…"));
            emit cancelRequested();
        });
        row->addWidget(cancel);
        row->addStretch();
        root->addLayout(row);
    }
}

void ProgressDialog::setProgress(int done, int total, const QString& stage) {
    if (cancelSent_) return;
    const bool finishing = stage.startsWith(QStringLiteral("Finishing"));
    const bool doneStage = stage == QLatin1String("Done");
    const double pct = total > 0 ? static_cast<double>(done) / total : 0.0;
    int percent = static_cast<int>(std::clamp(pct, 0.0, 1.0) * 100);
    if (finishing) percent = std::min(percent, 95);
    if (doneStage) percent = 100;
    bar_->setValue(percent);
    label_->setText(finishing || doneStage ? stage
                                           : QStringLiteral("%1  %2/%3").arg(stage).arg(done).arg(total));
    setWindowTitle(QStringLiteral("%1  %2%").arg(title_).arg(percent));
}

void ProgressDialog::finish() {
    forceClose_ = true;
    accept();
}

void ProgressDialog::closeEvent(QCloseEvent* event) {
    if (forceClose_) {
        event->accept();
        return;
    }
    if (!cancellable_) {
        event->ignore();
        return;
    }
    if (!cancelSent_) {
        cancelSent_ = true;
        label_->setText(QStringLiteral("Cancelling…"));
        emit cancelRequested();
    }
    event->ignore();
}

}  // namespace er
