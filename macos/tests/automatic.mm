// Runs in a disposable, uniquely identified bundle with a local release
// fixture.
#import "ReleaseUpdater.h"

@interface ReleaseUpdater (AutomaticCheck)
- (void)check:(id)sender;
@end

static void require(BOOL condition, NSString *message) {
    if (!condition) {
        NSLog(@"FAIL: %@", message);
        exit(1);
    }
}

static void finishCheck(NSMenuItem *check) {
    require(!check.enabled, @"update request started");
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:10];
    while (!check.enabled && deadline.timeIntervalSinceNow > 0) {
        [NSRunLoop.mainRunLoop
            runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
    require(check.enabled && [check.title hasPrefix:@"Up to Date"],
            @"finished a local check");
}

int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
        NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Drink"];
        menu.autoenablesItems = NO;
        ReleaseUpdater *updater = [[ReleaseUpdater alloc] initWithMenu:menu];
        NSMenuItem *toggle = [menu itemWithTitle:@"Automatic updates"];
        NSMenuItem *check = [menu itemWithTitle:@"Check for Updates…"];
        require(toggle && toggle.state == NSControlStateValueOff &&
                    check.enabled,
                @"disabled at launch with manual checks available");
        [updater check:nil];
        require(check.enabled, @"no automatic request while disabled");
        [menu performActionForItemAtIndex:[menu indexOfItem:check]];
        finishCheck(check);
        [menu performActionForItemAtIndex:[menu indexOfItem:toggle]];
        require(toggle.state == NSControlStateValueOn &&
                    [defaults boolForKey:@"AutomaticUpdates"],
                @"re-enabled checks persist");
        finishCheck(check);
        [menu performActionForItemAtIndex:[menu indexOfItem:toggle]];
        [updater check:nil];
        require(check.enabled && ![defaults boolForKey:@"AutomaticUpdates"],
                @"a late timer callback respects the saved opt-out");
        [defaults removeObjectForKey:@"AutomaticUpdates"];

        NSMenu *fresh = [[NSMenu alloc] initWithTitle:@"Drink"];
        fresh.autoenablesItems = NO;
        updater = [[ReleaseUpdater alloc] initWithMenu:fresh];
        require([fresh itemWithTitle:@"Automatic updates"].state ==
                    NSControlStateValueOn,
                @"release checks are enabled by default");
        finishCheck([fresh itemWithTitle:@"Checking for Updates…"]);
        [updater breakFinished];
    }
}
