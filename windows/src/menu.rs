//! Notification-area menu contents and the updater's menu state.

use crate::controller::Status;
use drink_core::INTERVAL_MINUTES;

/// Actions the menu can send.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Command {
    /// Show a break now.
    TakeBreak,
    /// Pause for an hour or resume.
    TogglePause,
    /// Quit Drink.
    Quit,
    /// Check for, or finish installing, a release update.
    Updates,
    /// Toggle launch and daily update checks.
    ToggleAutomatic,
    /// Select a supported reminder interval in minutes.
    Interval(u32),
}

impl Command {
    /// Identifier used by the Win32 menu and queued events.
    #[must_use]
    pub fn id(self) -> u32 {
        match self {
            Self::TakeBreak => 1,
            Self::TogglePause => 2,
            Self::Quit => 3,
            Self::Updates => 4,
            Self::ToggleAutomatic => 5,
            Self::Interval(minutes) if INTERVAL_MINUTES.contains(&minutes) => minutes,
            Self::Interval(_) => 0,
        }
    }

    /// The command for a menu identifier, if any.
    #[must_use]
    pub fn from_id(id: u32) -> Option<Self> {
        match id {
            1 => Some(Self::TakeBreak),
            2 => Some(Self::TogglePause),
            3 => Some(Self::Quit),
            4 => Some(Self::Updates),
            5 => Some(Self::ToggleAutomatic),
            minutes if INTERVAL_MINUTES.contains(&minutes) => Some(Self::Interval(minutes)),
            _ => None,
        }
    }
}

/// One line of the menu.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Entry {
    /// Disabled informational text.
    Label(String),
    /// A clickable item, possibly disabled.
    Action {
        /// What the item does.
        command: Command,
        /// Item text.
        text: String,
        /// Whether the item can be chosen.
        enabled: bool,
        /// Whether to draw a checkmark.
        checked: bool,
    },
    /// Nested choices, all delivered through the same command IDs.
    Submenu {
        /// Submenu title.
        text: String,
        /// Items in menu order.
        items: Vec<Self>,
    },
    /// A divider.
    Separator,
}

fn intervals(selected: u32) -> Entry {
    let items = INTERVAL_MINUTES
        .into_iter()
        .map(|minutes| Entry::Action {
            command: Command::Interval(minutes),
            text: match minutes {
                ..60 => format!("{minutes} minutes"),
                60 => "1 hour".into(),
                _ => format!("1 hour {} minutes", minutes - 60),
            },
            enabled: true,
            checked: minutes == selected,
        })
        .collect();
    Entry::Submenu {
        text: "Break every".into(),
        items,
    }
}

/// Build the menu for `status`. Release builds pass their updater state.
#[must_use]
pub fn entries(name: &str, status: &Status, updates: Option<Updates>) -> Vec<Entry> {
    let action = |command, text: &str| Entry::Action {
        command,
        text: text.into(),
        enabled: true,
        checked: false,
    };
    let mut menu = vec![Entry::Label(status.text.clone())];
    if status.microphone_unavailable {
        menu.push(Entry::Label("Microphone status unavailable".into()));
    }
    menu.push(Entry::Separator);
    menu.push(action(Command::TakeBreak, "Take break now"));
    menu.push(action(
        Command::TogglePause,
        if status.paused {
            "Resume"
        } else {
            "Pause for 1 hour"
        },
    ));
    menu.push(intervals(status.interval_minutes));
    menu.push(Entry::Separator);
    if let Some(updates) = updates {
        menu.push(Entry::Action {
            command: Command::ToggleAutomatic,
            text: "Automatic updates".into(),
            enabled: true,
            checked: updates.automatic,
        });
        menu.push(Entry::Action {
            command: Command::Updates,
            text: updates.label().into(),
            enabled: updates.state != State::Checking,
            checked: false,
        });
    }
    menu.push(action(Command::Quit, &format!("Quit {name}")));
    menu
}

/// Result of one update attempt.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(usize)]
pub enum Outcome {
    /// The installed version is the latest.
    Current = 0,
    /// A newer release replaced the executable.
    Installed = 1,
    /// Another update holds the install lock.
    Busy = 2,
    /// The check, download, verification or install failed.
    Failed = 3,
}

impl Outcome {
    /// Console message for `--check-for-updates`, and whether it succeeded.
    #[must_use]
    pub const fn report(self) -> (&'static str, bool) {
        match self {
            Self::Current => ("Up to date.", true),
            Self::Installed => ("Installed new release.", true),
            Self::Busy => ("Another update is in progress.", false),
            Self::Failed => ("Update failed.", false),
        }
    }

    /// Decode an outcome sent between threads.
    #[must_use]
    pub const fn from_code(code: usize) -> Self {
        match code {
            0 => Self::Current,
            1 => Self::Installed,
            2 => Self::Busy,
            _ => Self::Failed,
        }
    }
}

/// The updater's menu state.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Updates {
    /// Whether launch and daily checks and after-break restarts are enabled.
    pub automatic: bool,
    state: State,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum State {
    /// No check has finished yet.
    Idle,
    /// A check is running.
    Checking,
    /// The last check ended with this outcome.
    Done(Outcome),
}

/// What a menu click or the daily timer should do.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Request {
    /// Nothing; a check is already running or an update waits for a break.
    Ignore,
    /// Start a background check.
    Check,
    /// Relaunch into the installed update.
    Restart,
}

impl Updates {
    /// Initialize from the user's saved update preference.
    #[must_use]
    pub const fn new(automatic: bool) -> Self {
        Self {
            automatic,
            state: State::Idle,
        }
    }

    /// Menu text.
    #[must_use]
    pub const fn label(self) -> &'static str {
        match self.state {
            State::Idle => "Check for Updates…",
            State::Checking => "Checking for Updates…",
            State::Done(Outcome::Installed) => "Restart to Finish Update",
            State::Done(Outcome::Current) => "Up to Date · Check Again",
            State::Done(Outcome::Busy) => "Update in Progress · Check Again",
            State::Done(Outcome::Failed) => "Update Unavailable · Retry",
        }
    }

    /// Whether an installed update waits for a restart.
    #[must_use]
    pub const fn installed(self) -> bool {
        matches!(self.state, State::Done(Outcome::Installed))
    }

    /// Whether a completed break should launch an installed update.
    #[must_use]
    pub const fn restart_after_break(self) -> bool {
        self.automatic && self.installed()
    }

    /// Handle a check request. Manual requests restart into an installed update.
    pub const fn request(&mut self, manual: bool) -> Request {
        if self.installed() {
            return if manual {
                Request::Restart
            } else {
                Request::Ignore
            };
        }
        if matches!(self.state, State::Checking) || (!manual && !self.automatic) {
            return Request::Ignore;
        }
        self.state = State::Checking;
        Request::Check
    }

    /// Record a finished check.
    pub const fn finish(&mut self, outcome: Outcome) {
        self.state = State::Done(outcome);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn status(text: &str, microphone_unavailable: bool, paused: bool) -> Status {
        Status {
            text: text.into(),
            microphone_unavailable,
            paused,
            interval_minutes: 30,
        }
    }

    fn texts(menu: &[Entry]) -> Vec<String> {
        menu.iter()
            .map(|entry| match entry {
                Entry::Label(text) => format!("({text})"),
                Entry::Submenu { text, .. } => format!("{text} >"),
                Entry::Action { text, enabled, .. } => {
                    if *enabled {
                        text.clone()
                    } else {
                        format!("[{text}]")
                    }
                }
                Entry::Separator => "-".into(),
            })
            .collect()
    }

    #[test]
    fn development_menu_matches_the_mac_layout() {
        let menu = entries(
            "Drink Dev",
            &status("Next break in 30 min", false, false),
            None,
        );
        assert_eq!(
            texts(&menu),
            [
                "(Next break in 30 min)",
                "-",
                "Take break now",
                "Pause for 1 hour",
                "Break every >",
                "-",
                "Quit Drink Dev"
            ]
        );
    }

    #[test]
    fn release_menu_adds_updates_and_microphone_state() {
        let mut updates = Updates::new(true);
        assert_eq!(updates.request(false), Request::Check);
        let menu = entries("Drink", &status("Paused", true, true), Some(updates));
        assert_eq!(
            texts(&menu),
            [
                "(Paused)",
                "(Microphone status unavailable)",
                "-",
                "Take break now",
                "Resume",
                "Break every >",
                "-",
                "Automatic updates",
                "[Checking for Updates…]",
                "Quit Drink"
            ]
        );
        let commands: Vec<_> = menu
            .iter()
            .filter_map(|entry| match entry {
                Entry::Action { command, .. } => Some(*command),
                _ => None,
            })
            .collect();
        for command in &commands {
            assert_eq!(Command::from_id(command.id()), Some(*command));
        }
        assert_eq!(commands.len(), 5);
        assert_eq!(Command::from_id(0), None);
    }

    #[test]
    fn interval_menu_checks_only_the_selected_preset_and_round_trips_commands() {
        for selected in INTERVAL_MINUTES {
            let mut state = status("Paused", false, true);
            state.interval_minutes = selected;
            let menu = entries("Drink", &state, None);
            let Entry::Submenu { items, .. } = &menu[4] else {
                panic!("missing Break every submenu");
            };
            assert_eq!(
                texts(items),
                [
                    "30 minutes",
                    "45 minutes",
                    "1 hour",
                    "1 hour 15 minutes",
                    "1 hour 30 minutes"
                ]
            );
            for (item, minutes) in items.iter().zip(INTERVAL_MINUTES) {
                let Entry::Action {
                    command, checked, ..
                } = item
                else {
                    panic!("expected an interval command");
                };
                assert_eq!(
                    Command::from_id(command.id()),
                    Some(Command::Interval(minutes))
                );
                assert_eq!(*checked, minutes == selected);
            }
        }
        assert_eq!(Command::from_id(31), None);
        assert_eq!(Command::from_id(Command::Interval(3).id()), None);
    }

    #[test]
    fn updater_labels_and_requests_follow_each_outcome() {
        let mut updates = Updates::new(true);
        assert_eq!(updates.label(), "Check for Updates…");
        assert_eq!(updates.request(false), Request::Check);
        assert_eq!(updates.request(true), Request::Ignore);
        for (outcome, label) in [
            (Outcome::Current, "Up to Date · Check Again"),
            (Outcome::Busy, "Update in Progress · Check Again"),
            (Outcome::Failed, "Update Unavailable · Retry"),
        ] {
            assert_eq!(Outcome::from_code(outcome as usize), outcome);
            updates.finish(outcome);
            assert_eq!(updates.label(), label);
            assert!(!updates.installed());
            assert_eq!(updates.request(true), Request::Check);
        }
    }

    #[test]
    fn an_installed_update_waits_for_a_manual_restart() {
        assert_eq!(Outcome::Current.report(), ("Up to date.", true));
        assert_eq!(
            Outcome::Installed.report(),
            ("Installed new release.", true)
        );
        assert_eq!(
            Outcome::Busy.report(),
            ("Another update is in progress.", false)
        );
        assert_eq!(Outcome::Failed.report(), ("Update failed.", false));
        let mut updates = Updates::new(true);
        assert_eq!(updates.request(false), Request::Check);
        updates.finish(Outcome::Installed);
        assert_eq!(
            Outcome::from_code(Outcome::Installed as usize),
            Outcome::Installed
        );
        assert_eq!(Outcome::from_code(99), Outcome::Failed);
        assert_eq!(updates.label(), "Restart to Finish Update");
        assert!(updates.installed());
        assert!(updates.restart_after_break());
        assert_eq!(updates.request(false), Request::Ignore);
        assert_eq!(updates.request(true), Request::Restart);
    }

    #[test]
    fn opting_out_keeps_manual_checks_and_restarts_available() {
        let mut updates = Updates::new(false);
        assert_eq!(updates.request(false), Request::Ignore);
        let menu = entries("Drink", &status("Idle", false, false), Some(updates));
        assert!(menu.contains(&Entry::Action {
            command: Command::ToggleAutomatic,
            text: "Automatic updates".into(),
            enabled: true,
            checked: false,
        }));
        assert_eq!(updates.request(true), Request::Check);
        updates.finish(Outcome::Current);
        updates.automatic = true;
        assert_eq!(updates.request(false), Request::Check);
        updates.automatic = false;
        updates.finish(Outcome::Installed);
        assert!(!updates.restart_after_break());
        assert_eq!(updates.request(false), Request::Ignore);
        assert_eq!(updates.request(true), Request::Restart);
    }
}
