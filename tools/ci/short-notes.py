#!/usr/bin/env python3
"""short-notes.py FILE [OUT]: the few lines the game itself shows about a new version (release-notes/<tag>.short.txt -> NOTES.txt in the release).
Stops when the file is missing, empty, over 4 KB, not UTF-8, or holds a character the game would drop (src/host/update_job.c, plain): what is checked and signed
is what the player reads. The game shows the first four lines that aren't blank, a longer list ends with the line "What's new" (X), which opens all of it. """
import sys
path = sys.argv[1]
def no(why): sys.exit(f"::error::{path}: {why}")
try: raw = open(path, 'rb').read()
except OSError: no("it isn't there (the few lines the game shows about this version)")
if len(raw) > 4096: no(f"{len(raw)} bytes; the game takes 4096 at most")
try: text = raw.decode('utf-8')
except UnicodeDecodeError as e: no(f"not UTF-8 (byte {e.start})")
if not text.strip(): no("it is empty")
bad = sorted({c for c in text if c != '\n' and (ord(c) < 0x20 or 0x7f <= ord(c) < 0xa0 or 0x200b <= ord(c) <= 0x200f or 0x2028 <= ord(c) <= 0x202e or 0x2060 <= ord(c) <= 0x206f or ord(c) in (0xfeff, 0x61c))})
if bad: no("characters the game doesn't show: " + ' '.join(f"U+{ord(c):04X}" for c in bad) + " (Windows line ends? a tab?)")
lines = [l for l in text.split('\n') if l.strip()]
print(f"{path}: {len(raw)} bytes, {len(lines)} lines")
for l in lines[:4]: print("  " + l)
if len(lines) > 4: print(f"  (the game shows these four; {len(lines) - 4} more under What's new)")
if len(sys.argv) > 2: open(sys.argv[2], 'wb').write(raw)
