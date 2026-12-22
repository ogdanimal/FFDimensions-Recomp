#!/usr/bin/env python3
"""Route generator for the memory checks (docs/MEMORY-CHECKS.md): prints the script options of one run.
   monkey.py MODE SEED FRAMES VERSION [-t]    MODE = script (fixed: menu pages, settings, battles) | random (seeded pad / tap monkey)
   Same MODE, SEED, FRAMES, VERSION = the same options. 1.1.3 runs at about 2 frames per 1.2.0 frame (its start-up is longer)."""
import random, sys
mode, seed, end, ver = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
touch = '-t' in sys.argv
m = 2 if ver == '1.1.3' else 1
r = random.Random(seed)
a = []
# SDL gamepad button numbers: both hosts take pad-N through SDL's event queue (the pad path: remap, controller look)
BTN = {'a': 0, 'b': 1, 'x': 2, 'y': 3, 'back': 4, 'start': 6, 'l1': 9, 'r1': 10, 'up': 11, 'down': 12, 'left': 13, 'right': 14}
NK = 0  # the 1.1.3 host takes at most 512 keys (1024 events) and 128 taps
def k(f, n, h=2):
    global NK
    if m == 2 and NK >= 500: return
    NK += 1
    a.extend(['--key', f'{f}:pad-{BTN[n[4:]]}:{h}'])
NT = 0
def tap(f, x, y):
    global NT
    if NT < (120 if m == 2 else 10000): NT += 1; a.extend(['--tap', f'{f}:{x}:{y}'])
# the title's resume path (fixture: a save in the data folder)
if m == 1:
    for f, n in ((700, 'pad-a'), (820, 'pad-a'), (950, 'pad-up'), (1000, 'pad-a'), (1080, 'pad-a')): k(f, n)
    f = 1400
else:
    for f, n in ((2102, 'pad-a'), (2300, 'pad-a'), (2500, 'pad-up'), (2600, 'pad-a'), (3100, 'pad-a')): k(f, n)
    f = 3600
PADS = ['pad-a', 'pad-b', 'pad-up', 'pad-down', 'pad-left', 'pad-right', 'pad-x', 'pad-y', 'pad-l1', 'pad-r1']
W = [9, 4, 3, 7, 2, 3, 1, 1, 1, 2]
BATTLES = [1, 1, 5, 12, 156]
def settle(n=40): 
    global f
    f += n * m
if mode == 'title':  # title -> load -> title -> load: the main menu's Config page, "Return to title" (the Yes / No dialog defaults to No), then the title's own load
    for cyc in range(4):
        k(f, 'pad-start'); settle(60)  # (1.1.3 menus: the same pad path)
        for i in range(7): k(f, 'pad-down'); settle(8)
        k(f, 'pad-a'); settle(50)  # Config
        for i in range(3 + 2 * cyc): k(f, 'pad-down'); settle(8)  # the rows: one of these is Return to title (tried a few more each time)
        k(f, 'pad-a'); settle(40); k(f, 'pad-left'); settle(20); k(f, 'pad-a'); settle(300)  # Yes
        for i in range(3): k(f, 'pad-b'); settle(30)
        for n in ('pad-a', 'pad-a', 'pad-left', 'pad-a', 'pad-a'): k(f, n); settle(120)  # the title: tap to start, Resume, Yes, Load complete
        settle(300)
elif mode == 'capture':  # the settings opened once, then battles: the hidden frames and the asynchronous picture copies of savedpics.c
    k(f, 'pad-back'); settle(80)
    for i in range(3): k(f, 'pad-b'); settle(40)
    for b in (1, 5, 12):
        a.extend(['--battle', f'{f}:{b}']); settle(260)
        for i in range(12): k(f, 'pad-a'); settle(30)
        k(f, 'pad-back'); settle(60); k(f, 'pad-down'); settle(10); k(f, 'pad-a'); settle(40)
        for i in range(3): k(f, 'pad-b'); settle(40)
elif mode == 'script':
    for rnd in range(1):  # one round; 1.2.0 about 9,500 frames, 1.1.3 (fewer settings categories and battles) about 11,000
        # every main menu page: open, down i times, A, wait, B (page closes), B (menu closes)
        for page in range(8):
            k(f, 'pad-start'); settle(60)
            for i in range(page): k(f, 'pad-down'); settle(8)
            k(f, 'pad-a'); settle(50)
            for i in range(3): k(f, r.choice(['pad-down', 'pad-a', 'pad-right', 'pad-up'])); settle(12)
            for i in range(3): k(f, 'pad-b'); settle(30)
        # settings: open, every category, A into it, a few moves, B out; touch look switched with a tap while open
        k(f, 'pad-back'); settle(60)
        for cat in range(6 if m == 2 else 12):
            for i in range(cat): k(f, 'pad-down'); settle(6)
            k(f, 'pad-a'); settle(30)
            for i in range(5): k(f, r.choice(['pad-down', 'pad-a', 'pad-right', 'pad-left', 'pad-b'])); settle(10)
            if cat % 4 == 3: tap(f, 300 + cat * 20, 200); settle(20)
            k(f, 'pad-b'); settle(20)
            for i in range(cat): k(f, 'pad-up'); settle(6)
        for i in range(4): k(f, 'pad-b'); settle(30)
        # battles: attack, flee (L+R), game over by letting it run
        for b in BATTLES[:2] if m == 2 else BATTLES:
            a.extend(['--battle', f'{f}:{b}']); settle(150)
            for i in range(14): k(f, r.choice(['pad-a', 'pad-a', 'pad-down', 'pad-b'])); settle(25)
            k(f, 'pad-back'); settle(40); k(f, 'pad-b'); settle(40)
            for i in range(10): k(f, 'pad-a'); settle(40)
else:
    while f < end - 200 * m:
        md = r.choice(['menu', 'menu', 'settings', 'battle', 'battle', 'walk', 'resize'])  #
        if md == 'menu': k(f, 'pad-start'); settle(70)
        elif md == 'settings': k(f, 'pad-back'); settle(70)
        elif md == 'battle':
            a.extend(['--battle', f'{f}:{r.choice(BATTLES)}'])
            if m == 1 and r.random() < 0.4: a.extend(['--btl-win', f'{f + 500}:1'])  # the victory and result screens (1.2.0 host option)
            settle(200)
        elif md == 'save': a.extend(['--field-mode', f'{f}:0x30005']); settle(60)  # the save screen
        elif md == 'name': a.extend(['--name-entry', f'{f}:{r.randint(0, 3)}']); settle(60)  # the name entry (A / B / directions then type into it)
        elif md == 'resize': a.extend(['--key', f'{f}:size-{r.choice([640, 800, 1280, 1920, 1000])}x{r.choice([360, 480, 720, 1080, 1000])}:1']); settle(30)
        for i in range(r.randint(12, 30) if md != 'walk' else 6):
            n = r.choices(PADS + ['tap'], W + [2 if touch else 0])[0]
            if n == 'tap': tap(f, r.randint(20, 1260), r.randint(20, 700))
            else: k(f, n, r.choice([2, 2, 2, 30]) if n.startswith('pad-') and md == 'walk' else 2)
            settle(r.randint(14, 40))
        if md in ('menu', 'settings'):
            for i in range(4): k(f, 'pad-b'); settle(40)
        else:
            for i in range(6): k(f, 'pad-a'); settle(40)
print(' '.join(a), '--frames', max(end, f + 200 * m) if mode in ('script', 'title') else end)
