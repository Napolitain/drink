//! Monotonic water-break scheduling shared by the desktop adapters.

/// Supported reminder intervals, in menu order with the default first.
pub const INTERVAL_MINUTES: [u32; 5] = [30, 45, 60, 75, 90];
const MINUTE: u64 = 60_000;
/// Default time from the end of one break to the next, in milliseconds.
pub const INTERVAL: u64 = INTERVAL_MINUTES[0] as u64 * MINUTE;
/// Duration of a visible break, in milliseconds.
pub const BREAK: u64 = 30_000;
/// Continuous quiet time required after a deferral, in milliseconds.
pub const GRACE: u64 = 10_000;
/// Duration of a manual pause, in milliseconds.
pub const PAUSE: u64 = 60 * 60 * 1000;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum State {
    Counting(u64),
    Waiting,
    Grace(u64),
    Visible(u64),
    Paused(u64),
    PausedAway(u64),
    Away,
}

/// Consumes complete activity snapshots on changes and at its next deadline.
/// All timestamps must come from the same monotonic millisecond clock.
#[derive(Debug)]
pub struct Scheduler {
    state: State,
    interval_minutes: u32,
}

impl Scheduler {
    /// Start a fresh interval.
    #[must_use]
    pub const fn new(now: u64) -> Self {
        Self {
            state: State::Counting(now.saturating_add(INTERVAL)),
            interval_minutes: INTERVAL_MINUTES[0],
        }
    }

    /// Currently selected reminder interval, in minutes.
    #[must_use]
    pub const fn interval_minutes(&self) -> u32 {
        self.interval_minutes
    }

    /// Start a fresh countdown when a different preset is selected. Keep
    /// pauses, absences and breaks already due or on screen intact. Invalid
    /// persisted values leave the current interval (initially 30 minutes) alone.
    pub fn set_interval(&mut self, now: u64, minutes: u32) {
        if minutes == self.interval_minutes || !INTERVAL_MINUTES.contains(&minutes) {
            return;
        }
        self.interval_minutes = minutes;
        // A menu can stay open past the deadline and delay the timer callback.
        if matches!(self.state, State::Counting(end) if now < end) {
            self.restart(now);
        }
    }

    const fn countdown(&self, now: u64) -> State {
        State::Counting(now.saturating_add(self.interval_minutes as u64 * MINUTE))
    }

    /// Apply session presence and the union of all currently active blockers.
    pub const fn update(&mut self, now: u64, present: bool, blocked: bool) {
        self.state = match self.state {
            State::Paused(end) | State::PausedAway(end) if now < end => {
                if present {
                    State::Paused(end)
                } else {
                    State::PausedAway(end)
                }
            }
            _ if !present => State::Away,
            State::Away | State::PausedAway(_) => self.countdown(now),
            State::Visible(_) if blocked => State::Waiting,
            State::Visible(end) if now >= end => self.countdown(now),
            State::Counting(end) | State::Grace(end) if now >= end => Self::due(now, blocked),
            State::Grace(_) if blocked => State::Waiting,
            State::Waiting if !blocked => State::Grace(now.saturating_add(GRACE)),
            State::Paused(_) => Self::due(now, blocked),
            _ => self.state,
        };
    }

    const fn due(now: u64, blocked: bool) -> State {
        if blocked {
            State::Waiting
        } else {
            State::Visible(now.saturating_add(BREAK))
        }
    }

    /// Ask for a break immediately, respecting session and activity protection.
    pub const fn request_break(&mut self, now: u64, present: bool, blocked: bool) {
        self.state = if present {
            Self::due(now, blocked)
        } else {
            State::Away
        };
    }

    /// Suppress breaks for one hour, including if the session locks.
    pub const fn pause(&mut self, now: u64) {
        self.state = State::Paused(now.saturating_add(PAUSE));
    }

    /// Start a new interval after explicit dismissal or manual resume.
    pub const fn restart(&mut self, now: u64) {
        self.state = self.countdown(now);
    }

    /// Absolute time for the next update, or zero while waiting for an event.
    #[must_use]
    pub const fn deadline(&self) -> u64 {
        match self.state {
            State::Counting(end)
            | State::Grace(end)
            | State::Paused(end)
            | State::PausedAway(end)
            | State::Visible(end) => end,
            State::Waiting | State::Away => 0,
        }
    }

    /// Whether windows should currently cover the displays.
    #[must_use]
    pub const fn visible(&self) -> bool {
        matches!(self.state, State::Visible(_))
    }

    /// Whether a due break is waiting for activity to end or a grace period to pass.
    #[must_use]
    pub const fn pending(&self) -> bool {
        matches!(self.state, State::Waiting | State::Grace(_))
    }

    /// Whether an explicit one-hour pause is in effect.
    #[must_use]
    pub const fn paused(&self) -> bool {
        matches!(self.state, State::Paused(_) | State::PausedAway(_))
    }
}
