/* shareout.h on macOS. One copy: the 1.1.3 engine object leaves these undefined and binds to this one, as net_mac.m. The bytes go to the clipboard at once: SDL
 * hands a picture out only when it is pasted, and it would be gone with the program */
#import <Cocoa/Cocoa.h>
#include <stddef.h>
#include <stdint.h>

int hidewin_kept(const char *what);  /* hidewin.h: a hidden test run */

int so_mac_copy(const uint8_t *png, size_t n) {
    @autoreleasepool {
        NSPasteboard *p = [NSPasteboard generalPasteboard];
        [p clearContents];
        return [p setData:[NSData dataWithBytes:png length:n] forType:NSPasteboardTypePNG] ? 0 : -1;
    }
}
int so_mac_show(const char *path) {  /* Finder, the file chosen */
    if (hidewin_kept("opening a browser or a folder")) return 0;
    @autoreleasepool {
        NSString *s = [NSString stringWithUTF8String:path];
        if (!s || ![[NSFileManager defaultManager] fileExistsAtPath:s]) return -1;
        [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ [NSURL fileURLWithPath:s] ]];
        return 0;
    }
}
/* winopts.c fs_poll: full screen that has not come. SDL cannot ask again: it waits for the answer to its first wish, which macOS dropped. So the window is
 * asked itself; SDL hears of it as of the green button. 1 = asked */
int mac_fullscreen_ask(void *nswindow) {
    @autoreleasepool {
        NSWindow *w = (__bridge NSWindow *)nswindow;
        if (!w || [w styleMask] & NSWindowStyleMaskFullScreen) return 0;
        [w toggleFullScreen:nil];
        return 1;
    }
}
