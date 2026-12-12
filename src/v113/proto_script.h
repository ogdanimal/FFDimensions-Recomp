/* Scripted touch input and GameClass dumps for both 1.1.3 hosts (main_proto.c headless, main_win.c window, also inside the Android app):
 *   --tap N:x:y              touch down at frame N, up at N+2
 *   --tapevery FROM:TO:STEP:x:y   a tap every STEP frames
 *   --hold FROM:TO:x:y[:dx:dy]    finger down FROM at x,y, held at x+dx,y+dy until TO
 *   --gcdump N:file          0x80000 bytes of GameClass after frame N
 *   --script-size WxH        the coordinates above are for a WxH window (default: the window's own size); they are scaled to the real one
 * Moved from main_proto.c 12-10 so the app's window host can run tools/v113/route.sh's script (launcher item 4 Android). */
#pragma once

int proto_script_option(const char *opt, const char *val);  /* 1 = consumed (opt + val) */
void proto_script_input(int frame, int win_w, int win_h);   /* before the frame's render */
void proto_script_after(int frame);                         /* after it (dumps) */
