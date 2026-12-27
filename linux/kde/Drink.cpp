#include "Drink.h"
#include "AppImageUpdate.h"
#include <QApplication>
#include <QScreen>
#include <algorithm>
#include <chrono>

namespace kde {
Drink::Drink(bool development, AppImageUpdate *updates,
             std::function<std::uint64_t()> clock)
    : now(std::move(clock)), scheduler(drink::new_scheduler(now())),
      settings(development), foreground(settings.protectedGames()) {
    scheduler->set_interval(now(), settings.intervalMinutes());
    timer.setSingleShot(true);
    timer.setTimerType(Qt::PreciseTimer);
    connect(&timer, &QTimer::timeout, this, &Drink::update);
    connect(&session, &Session::changed, this, &Drink::update);
    connect(&foreground, &Foreground::changed, this, &Drink::update);
    connect(&foreground, &Foreground::otherAppActivated, this,
            &Drink::finishBreak);
    connect(
        qApp, &QGuiApplication::focusWindowChanged, this,
        [this](const QWindow *window) {
            if (window == nullptr && !foreground.isAvailable()) {
                finishBreak();
            }
        },
        Qt::QueuedConnection);
    connect(qApp, &QGuiApplication::screenAdded, this, &Drink::update);
    connect(qApp, &QGuiApplication::screenRemoved, this, &Drink::update);
    connect(&windows, &BreakWindows::dismissed, this, &Drink::finishBreak,
            Qt::QueuedConnection);
    setupMenu(updates);
    connectAudio();
    update();
}

void Drink::finishBreak() {
    if (scheduler->visible()) {
        scheduler->restart(now());
        update();
    }
}

void Drink::setupMenu(AppImageUpdate *updates) {
    tray.setStandardActionsEnabled(false);
    tray.setIsMenu(true);
    tray.setTitle(QCoreApplication::applicationName());
    tray.setIconByPixmap(QIcon(":/drink/drink.svg"));
    tray.setStatus(KStatusNotifierItem::Active);
    auto &menu = *tray.contextMenu();
    status = menu.addAction(QString());
    micStatus = menu.addAction("Microphone status unavailable");
    gameStatus = menu.addAction("Foreground game status unavailable");
    saveError = menu.addAction("Could not save setting");
    saveError->setVisible(false);
    for (auto *label : {status, micStatus, gameStatus, saveError}) {
        label->setEnabled(false);
    }
    menu.addSeparator();
    menu.addAction("Take break now", this, [this] {
        scheduler->request_break(now(), present(), blocked());
        update();
    });
    pause = menu.addAction("Pause for 1 hour", this, [this] {
        if (scheduler->paused()) {
            scheduler->restart(now());
        } else {
            scheduler->pause(now());
        }
        update();
    });
    addIntervals(menu);
    menu.addSeparator();
    if (updates != nullptr && updates->enabled()) {
        addUpdates(menu, *updates);
    }
    menu.addAction("Quit " + QCoreApplication::applicationName(), qApp,
                   &QCoreApplication::quit);
    connect(&menu, &QMenu::aboutToShow, this, &Drink::refreshMenu);
}

void Drink::addUpdates(QMenu &menu, AppImageUpdate &updates) {
    auto *toggle = menu.addAction("Automatic updates");
    toggle->setCheckable(true);
    toggle->setChecked(updates.automatic());
    connect(toggle, &QAction::triggered, this,
            [this, toggle, &updates](bool enabled) {
                const bool saved = settings.saveAutomaticUpdates(enabled);
                saveError->setVisible(!saved);
                if (saved) {
                    updates.setAutomatic(enabled);
                }
                toggle->setChecked(updates.automatic());
            });
    auto *action = menu.addAction(updates.menuText(), &updates, [&updates] {
        if (updates.ready()) {
            updates.restartIfReady();
        } else {
            updates.check();
        }
    });
    auto refresh = [&updates, action] {
        action->setText(updates.menuText());
        action->setEnabled(!updates.checking());
    };
    connect(&updates, &AppImageUpdate::changed, action, refresh);
    connect(this, &Drink::breakFinished, &updates,
            &AppImageUpdate::restartAfterBreak);
    refresh();
}

static QString intervalTitle(std::uint32_t minutes) {
    if (minutes < 60) {
        return QString("%1 minutes").arg(minutes);
    }
    return minutes == 60 ? QString("1 hour")
                         : QString("1 hour %1 minutes").arg(minutes - 60);
}

void Drink::addIntervals(QMenu &menu) {
    auto *choices = menu.addMenu("Break every");
    for (const auto minutes : drink::interval_options()) {
        auto *choice = choices->addAction(intervalTitle(minutes));
        intervals.addAction(choice);
        choice->setData(minutes);
        choice->setCheckable(true);
        choice->setChecked(minutes == scheduler->interval_minutes());
    }
    connect(&intervals, &QActionGroup::triggered, this,
            [this](QAction *choice) {
                const auto minutes = choice->data().toUInt();
                if (minutes == scheduler->interval_minutes()) {
                    return;
                }
                const bool saved = settings.saveInterval(minutes);
                saveError->setVisible(!saved);
                if (saved) {
                    scheduler->set_interval(now(), minutes);
                    update();
                } else {
                    for (auto *item : intervals.actions()) {
                        item->setChecked(item->data().toUInt() ==
                                         scheduler->interval_minutes());
                    }
                }
            });
}

void Drink::connectAudio() {
    audioEvents.reset();
    microphone.reset();
    microphone = std::make_unique<drink::Microphone>();
    if (microphone->fd() < 0) {
        QTimer::singleShot(5000, this, &Drink::connectAudio);
        return;
    }
    audioEvents = std::make_unique<QSocketNotifier>(microphone->fd(),
                                                    QSocketNotifier::Read);
    connect(audioEvents.get(), &QSocketNotifier::activated, this, [this] {
        const auto sample = microphone->dispatch();
        if (microphone->fd() < 0) {
            audioEvents->setEnabled(false);
            QTimer::singleShot(5000, this, &Drink::connectAudio);
        }
        if (sample != audio) {
            audio = sample;
            update();
        }
    });
}

std::uint64_t Drink::monotonicMilliseconds() {
    using namespace std::chrono;
    static const auto origin = steady_clock::now();
    const auto elapsed =
        duration_cast<milliseconds>(steady_clock::now() - origin);
    return static_cast<std::uint64_t>(elapsed.count());
}

bool Drink::present() const {
    return session.present() &&
           std::ranges::any_of(QGuiApplication::screens(),
                               [](auto *s) { return !s->name().isEmpty(); });
}
bool Drink::blocked() const {
    return audio == drink::Activity::Active || foreground.gameActive();
}

void Drink::update() {
    const bool wasVisible = windows.visible();
    const bool here = present();
    const bool busy = blocked();
    scheduler->update(now(), here, busy);
    windows.sync(scheduler->visible());
    const auto deadline = scheduler->deadline();
    timer.stop();
    if (deadline != 0) {
        const auto current = now();
        timer.start(
            static_cast<int>(deadline > current ? deadline - current : 0));
    }
    refreshMenu();
    if (wasVisible && !scheduler->visible() && !scheduler->paused() &&
        !scheduler->pending() && here && !busy) {
        emit breakFinished();
    }
}

void Drink::refreshMenu() {
    const auto time = now();
    const auto end = scheduler->deadline();
    const auto minutes = end > time ? (end - time + 59999) / 60000 : 0;
    QString text;
    if (scheduler->paused()) {
        text = QString("Paused · %1 min left").arg(minutes);
    } else if (!present()) {
        text = "Waiting for your return";
    } else if (scheduler->visible()) {
        text = "Water break · hold Esc to end";
    } else if (!scheduler->pending()) {
        text = QString("Next break in %1 min").arg(minutes);
    } else if (audio == drink::Activity::Active) {
        text = "Break due · microphone in use";
    } else if (foreground.gameActive()) {
        text = "Break due · game in foreground";
    } else {
        text = "Break due · waiting for ten quiet seconds";
    }
    status->setText(text);
    pause->setText(scheduler->paused() ? "Resume" : "Pause for 1 hour");
    micStatus->setVisible(audio == drink::Activity::Unavailable);
    gameStatus->setVisible(!foreground.isAvailable());
}
} // namespace kde
