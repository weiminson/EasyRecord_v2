#pragma once

#include <QDialog>

class QLabel;
class QProgressBar;

namespace er {

class ProgressDialog final : public QDialog {
    Q_OBJECT
public:
    ProgressDialog(QWidget* parent, const QString& title, const QString& headline, const QString& detail, bool cancellable);
    void setProgress(int done, int total, const QString& stage);
    void finish();

signals:
    void cancelRequested();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    bool cancellable_ = false;
    bool cancelSent_ = false;
    bool forceClose_ = false;
    QString title_;
    QProgressBar* bar_ = nullptr;
    QLabel* label_ = nullptr;
};

}  // namespace er
