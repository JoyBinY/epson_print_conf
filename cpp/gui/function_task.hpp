#pragma once

#include <functional>

#include <QString>
#include <QThread>

namespace epson::gui {

// Runs a std::function in a background thread and emits its textual result.
// The function returns a pair: (log text, optional JSON payload for tree view).
class FunctionTask : public QThread {
    Q_OBJECT
public:
    using Result = std::pair<QString, QString>;

    explicit FunctionTask(std::function<Result()> fn, QObject* parent = nullptr)
        : QThread(parent), fn_(std::move(fn)) {}

signals:
    void finishedWithResult(const QString& log, const QString& json);

protected:
    void run() override {
        const Result result = fn_();
        emit finishedWithResult(result.first, result.second);
    }

private:
    std::function<Result()> fn_;
};

}  // namespace epson::gui
