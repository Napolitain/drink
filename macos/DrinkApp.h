#import <AppKit/AppKit.h>

@interface DrinkApp : NSObject <NSApplicationDelegate, NSMenuDelegate>
@property(nonatomic, readonly) NSStatusItem *item;
- (void)takeBreak:(id)sender;
- (void)togglePause:(id)sender;
@end
