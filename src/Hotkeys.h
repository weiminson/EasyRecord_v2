#pragma once

#include <QObject>

namespace er {

class GlobalHotkeys final : public QObject {
    Q_OBJECT
public:
    explicit GlobalHotkeys(QObject* parent = nullptr);
    ~GlobalHotkeys() override;

    void start();
    void stop();
    void emitKey(bool isF7);

signals:
    void f7Pressed();
    void f8Pressed();

private:
    void threadMain();

    class Thread;
    Thread* thread_ = nullptr;
    bool alive_ = false;
};

}  // namespace er
