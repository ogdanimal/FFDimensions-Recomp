/* macOS (owner 12-18 via ORCH, M): a native open panel that takes a file OR a folder. SDL's macOS file dialog chooses files only,
 * so a folder import (custom assets: "a folder or a .zip") meant "any file inside it". datadir_pick_file calls this first on macOS.
 * Returns 1 = chosen (out = the POSIX path), 0 = cancelled, -1 = not possible here (not the main thread): the caller falls back
 * to SDL's dialog. The panel is modal; the game's window gets the focus back when it closes. */
#import <AppKit/AppKit.h>
#include <stdio.h>
#include <string.h>

int hidewin_kept(const char *what);  /* hidewin.h: a hidden test run */

int ffd_mac_pick_any(char *out, size_t n) {
    if (hidewin_kept("a file dialog")) return 0;
    if (![NSThread isMainThread]) return -1;
    int r = 0;
    @autoreleasepool {
        NSWindow *game = [NSApp keyWindow];
        NSOpenPanel *p = [NSOpenPanel openPanel];
        p.canChooseFiles = YES;
        p.canChooseDirectories = YES;
        p.allowsMultipleSelection = NO;
        p.resolvesAliases = YES;
        p.message = @"Choose a folder or a .zip file";
        p.prompt = @"Choose";
        if ([p runModal] == NSModalResponseOK && p.URLs.count > 0) {
            const char *s = p.URLs[0].fileSystemRepresentation;
            if (s && strlen(s) < n) { snprintf(out, n, "%s", s); r = 1; }
        }
        if (game) [game makeKeyAndOrderFront:nil];
    }
    return r;
}
