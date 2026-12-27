#pragma once
#include "BreakWindows.h"
#include "Foreground.h"
#include "Microphone.h"
#include "Session.h"
#include "Settings.h"
#include "drink-macos-bridge/src/lib.rs.h"
#include <KStatusNotifierItem>
#include <QActionGroup>
#include <QMenu>
#include <QSocketNotifier>
#include <functional>

namespace kde {
class AppImageUpdate;
class Drink : public QObject {
    Q_OBJECT
public:
    explicit Drink(
        bool development, AppImageUpdate *updates = nullptr,
        std::function<std::uint64_t()> clock = monotonicMilliseconds);
    void update();

signals:
    void breakFinished();

private:
    static std::uint64_t monotonicMilliseconds();
    void setupMenu(AppImageUpdate *updates);
    void addIntervals(QMenu &menu);
    void addUpdates(QMenu &menu, AppImageUpdate &updates);
    void finishBreak();
    void connectAudio();
    void refreshMenu();
    [[nodiscard]] bool present() const;
    [[nodiscard]] bool blocked() const;
    std::function<std::uint64_t()> now;
    rust::Box<drink::Scheduler> scheduler;
    drink::Settings settings;
    Session session;
    Foreground foreground;
    BreakWindows windows;
    std::unique_ptr<drink::Microphone> microphone;
    std::unique_ptr<QSocketNotifier> audioEvents;
    drink::Activity audio = drink::Activity::Unavailable;
    QTimer timer;
    KStatusNotifierItem tray;
    QActionGroup intervals{nullptr};
    QAction *status = nullptr;
    QAction *micStatus = nullptr;
    QAction *gameStatus = nullptr;
    QAction *saveError = nullptr;
    QAction *pause = nullptr;
};
} // namespace kde
