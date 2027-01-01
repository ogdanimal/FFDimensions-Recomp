/* "More info" of the settings (owner 12-24; the texts: B, docs/decomp/SETTINGS-MORE-INFO-DRAFT.md): what a row is for, a bullet for each choice (at most 60 letters),
 * an example where it helps. Easy words, never a long paragraph. The short help line stays as it is. Included by settings_menu.inc */
static const char *const k_row_more[R_COUNT] = {
    [R_TITLE] =
        "Go back to the title screen?\n"
        "• The game asks first\n"
        "• What you haven't saved is lost\n"
        "• In a run, you stay in your run\n"
        "Example: you want to load an older save.",
    [R_VER] =
        "Which version do you want to play?\n"
        "• The other version starts next time\n"
        "• Both versions use the same saves\n"
        "Example: pick 1.1.3, close the game and open it again.",
    [R_LANG] =
        "Which language should the game use?\n"
        "• Auto: the language of your system\n"
        "• The text changes right away\n"
        "• In a battle or a scene, it waits until that is over",
    [R_FOLLY] =
        "A new way to play the game!\n"
        "• Job Fiesta: play with rules for your jobs\n"
        "• Shuffle: chests, shops, monsters and more are mixed up\n"
        "• A run has its own saves. Your normal saves are safe\n"
        "Example: play with only four random jobs.",
    [R_RUNCODE] =
        "Do you want to see the code while you play?\n"
        "• On: it stands small in a corner\n"
        "• Off: it's hidden\n"
        "Example: turn it on for a video, so others can play your run.",
    [R_DIFF] =
        "How strong are the monsters?\n"
        "• Easy: they have less HP and hit half as hard\n"
        "• Normal: the same as always\n"
        "• Hard: they have more HP and hit harder\n"
        "• It counts from the next battle\n"
        "Example: on Hard, a monster with 100 HP has 150.",
    [R_FOLLOW] =
        "Do monsters get stronger with you?\n"
        "• Off: no, they stay the same\n"
        "• On: yes, and weaker if you're weak\n"
        "• EXP, Gil and items stay the same\n"
        "Example: you trained a lot. The next boss did too!",
    [R_LVCAP] =
        "How high can your level get?\n"
        "• 99: the same as always\n"
        "• 150 or 255: you can go higher\n"
        "• With more than 99, HP can go over 9999\n"
        "• Going back to 99 keeps your EXP\n"
        "Example: with 255, you still get stronger after level 99.",
    [R_ENC] =
        "How often do monsters attack you?\n"
        "• 1x: the same as always\n"
        "• More: more fights\n"
        "• Less: fewer fights, but also less EXP\n"
        "• Off: no monsters on the way. A click on the right stick does it too\n"
        "Example: with 0.5x, you only get about half the fights.",
    [R_BSPEED] =
        "How fast are the battles?\n"
        "• 1x: the same as always\n"
        "• More: everything is faster, the monsters too\n"
        "Example: with 2x, a battle takes half as long.",
    [R_TURNMARK] =
        "Whose turn is it? A small arrow shows you.\n"
        "• Auto: above the head, but at the side for touch\n"
        "• Side: left of the hero, as in the original\n"
        "• Above head: it points down at the hero",
    [R_RUN] =
        "Do your heroes sprint all the time?\n"
        "• Sprint: walk twice as fast\n"
        "• Off: only while you hold B or the left trigger\n"
        "• On: always\n"
        "• Not when you ride, for example a chocobo\n"
        "Example: with On, big towns are quicker to cross.",
    [R_EXP] =
        "You need EXP to level up.\n"
        "• 1x: the same as always\n"
        "• More: you level up faster\n"
        "• Less: you level up slower\n"
        "• Off: you never level up in battles\n"
        "Example: 2x gives you 200 EXP and not 100.",
    [R_GIL] =
        "Gil is your money.\n"
        "• 1x: the same as always\n"
        "• More: you get rich faster\n"
        "• Less: you have to save up\n"
        "• Off: no Gil from battles\n"
        "Example: 2x gives you 200 Gil and not 100.",
    [R_JP] =
        "Jobs need AP to learn new things.\n"
        "• 1x: the same as always\n"
        "• More: jobs learn faster\n"
        "• Less: jobs learn slower\n"
        "• Off: jobs learn nothing in battles\n"
        "Example: 2x gives you 20 AP and not 10.",
    [R_DROPRATE] =
        "How often do monsters drop an item?\n"
        "• 1x: the same as always\n"
        "• More: you get items more often\n"
        "• One monster still drops only one item\n"
        "• Some monsters never drop anything\n"
        "Example: with 2x, 4 drops in 100 fights become 8.",
    [R_SAVEANY] =
        "Save anywhere and continue from the same spot.\n"
        "You can't save:\n"
        "• In a battle\n"
        "• While people talk\n"
        "• On a chocobo, a ship or an airship\n"
        "• In a Rift\n"
        "Keep a spare save, so you can always go back.",
    [R_STEALRATE] =
        "How often do Steal and Mug get an item?\n"
        "• 1x: the same as always\n"
        "• More: it works more often\n"
        "• You can steal only one item from each monster\n"
        "• Stealing Gil stays the same\n"
        "Example: with 1.5x, 50 of 100 tries become 75.",
    [R_INVINCIBLE] =
        "Can monsters hurt you?\n"
        "• Off: yes\n"
        "• On: no, you never lose HP in battles\n"
        "• You still lose the few fights the story wants you to lose\n"
        "Example: turn it on if you just want to look around.",
    [R_ANYJOB] =
        "Can Light heroes take Dark jobs, and the other way round?\n"
        "• Off: each side has its own jobs\n"
        "• On: the Job page gets a second list\n"
        "• Turned off again, such a hero becomes Jobless\n"
        "Example: Sol is a Light hero. With On, he can be a Ranger.",
    [R_JOBPTS] =
        "Job levels stop at a limit, and job points raise it. You can change both here.\n"
        "• Pick how many points the story gives you, or add extra ones\n"
        "• Pick the limit: how high levels can go without points, 0 to 20\n"
        "• Take points back and use them for another job\n"
        "• Pick if a job then keeps or loses its levels and abilities\n"
        "Example: take 2 points back from Monk and use them for Thief.",
    [R_CHEATS] =
        "A little help when you need it.\n"
        "• Refill HP / MP: everybody is full again\n"
        "• Add 10,000 Gil: money for the next shop\n"
        "• Only while you walk around, not in a battle or a scene\n"
        "Example: fill up before a big boss.",
    [R_RESTORE] =
        "Go back to an older save.\n"
        "• The game keeps a copy of your save when it starts\n"
        "• It keeps the last 10\n"
        "• The one you pick is loaded at the next start\n"
        "• Your save of now is kept too\n"
        "Example: you saved in a bad place. Take yesterday's save!",
    [R_SAVEIMP] =
        "Bring a save from somewhere else.\n"
        "• Pick a save.bin, or a .zip with one inside\n"
        "• It replaces your save at the next start\n"
        "• Your save of now is kept as a backup\n"
        "Example: you played on your phone. Go on here!",
    [R_SAVEEXP] =
        "Take your save with you.\n"
        "• It makes a copy of your save\n"
        "• You pick the place\n"
        "Example: do this before you remove the game.",
    [R_IMPORT] =
        "Add the other version of the game.\n"
        "• You need your own files from Google Play\n"
        "• After that, you can switch under Game version",
    [R_REMOVE] =
        "Make room on your disk.\n"
        "• It deletes the version that you don't play now\n"
        "• Your saves stay\n"
        "• You can import it again later",
    [R_DATADIR] =
        "Where are your saves and game files?\n"
        "• Pick another folder, and everything moves there\n"
        "• It is copied and checked first, then removed here\n"
        "• A folder that has game data already is used as it is\n"
        "Example: move it to a disk with more room.",
    [R_SHORTCUT] =
        "Do you want the game's own icon?\n"
        "• It puts a new icon on your home screen\n"
        "• The app's icon stays as it is",
    [R_LOGDIR] =
        "Something went wrong? This file helps us find it.\n"
        "• The game writes down what it does\n"
        "• Send it when you report a problem",
#ifdef __APPLE__
    [R_MODE] =
        "How big is the game on your screen?\n"
        "• Window: a normal window\n"
        "• Fullscreen: the whole screen\n"
        "Example: F11 also switches it.",
#else
    [R_MODE] =
        "How big is the game on your screen?\n"
        "• Window: a normal window\n"
        "• Borderless: the whole screen, easy to switch away from\n"
        "• Exclusive: the whole screen, just for the game\n"
        "Example: F11 also switches it.",
#endif
    [R_SIZE] =
        "How big is the window?\n"
        "• Bigger: more to see, and more work for your computer\n"
        "• You can also pull at the edges of the window",
    [R_FPS] =
        "How many pictures do you see in a second?\n"
        "• Display rate: as many as your screen can show\n"
        "• Some numbers look a bit jumpy on your screen\n"
        "• The help line then tells you better ones\n"
        "• 30: saves battery, but things move less smoothly\n"
        "• The game itself does not get faster\n"
        "Example: you have a 120 Hz screen. Try 120!",
    [R_VSYNC] =
        "Do you see lines through the picture when it moves?\n"
        "• On: no lines\n"
        "• Off: a bit faster, but there can be lines",
    [R_LOWLAT] =
        "Does the game feel slow when you press a button?\n"
        "• On: each picture shows up a bit sooner\n"
        "• Off: your screen sets the pace. A bit slower, but steady\n"
        "• Does the picture jump? Turn it off",
    [R_WS] =
        "How wide is the picture?\n"
        "• Off: like the old game, with black bars\n"
        "• 16:9 or 21:9: a wider picture\n"
        "• Fit window: as wide as your window\n"
        "Example: with Fit window, you see more of the town.",
    [R_SCALING] =
        "How does the picture fill the window?\n"
        "• Fit: as big as it can be\n"
        "• Pixel-perfect: every pixel is the same size\n"
        "• With Pixel-perfect, you see more around the edges",
    [R_FZOOM] =
        "How much of the map do you see?\n"
        "• Off: the same as always\n"
        "• 1.25x or 1.5x: more of the map, but smaller\n"
        "• Menus and battles stay the same\n"
        "Example: in a big cave, you see the way sooner.",
    [R_FILTER] =
        "How do the pictures look up close?\n"
        "• Original: soft\n"
        "• Sharp: clear, with even pixels\n"
        "• Nearest: hard little squares",
    [R_SS] =
        "Do you want smoother edges?\n"
        "• Off: the same as always\n"
        "• 2x: smoother, but more work for your device\n"
        "Example: turn it off if the game gets slow.",
    [R_POST] =
        "A special look for the whole picture.\n"
        "• Off: the same as always\n"
        "• CRT-lite: thin lines, like an old TV\n"
        "• Sharp pixels: small and clear, then made big",
    [R_UPSCALE] =
        "Makes small pictures sharper.\n"
        "• Off: the same as always, a bit soft\n"
        "• Scale2x, Scale3x: sharp, with small steps at the edges\n"
        "• xBR, xBRZ: sharp, with smooth edges\n"
        "Example: look at your hero's hair and try them all.",
    [R_MOTION] =
        "Does walking look jumpy?\n"
        "• Off: the same as always\n"
        "• On: everything moves smoothly\n"
        "• The game itself does not get faster",
    [R_PIXEL] =
        "Do you want classic pixel art?\n"
        "• Off: HD, the game's own look\n"
        "• On: the pixel art you added\n"
        "• What it doesn't have stays HD\n"
        "Example: get your art first with \"Import pixel art\".",
    [R_PXPRESET] =
        "Which pixel art do you want to see?\n"
        "• Pixel Mix: for each picture, the better one of your packs\n"
        "• One pack: only the art of that maker\n"
        "• Original i-mode: only the old phone game\n"
        "• Custom: what you chose with \"Customize\"\n"
        "Example: picking a pack here takes the place of Custom.",
    [R_PXCUST] =
        "Do you like some of the pixel art, but not all of it?\n"
        "• Choose HD or pixel art for each kind of picture\n"
        "• To undo it, pick an art pack again\n"
        "Example: pixel heroes, but HD towns.",
    [R_PIXIMP] =
        "Bring your own pixel art into the game.\n"
        "• Pick a folder or a .zip\n"
        "• Old phone game files, pictures and fonts all work\n"
        "• Your files are copied.",
    [R_PXRM] =
        "Take the pixel art out again.\n"
        "• The game and your saves stay\n"
        "• The files you got it from stay too\n"
        "• You are asked before anything goes",
    [R_CUSTRM] =
        "Take the imported pixel art out again.\n"
        "• The game and your saves stay\n"
        "• The files you got it from stay too\n"
        "• With more than one pack, you can pick one",
    [R_KEEPRM] =
        "The files you imported last are kept here.\n"
        "• A new version can make the art better with them\n"
        "• Removing them frees room. Your art stays",
    [R_PXMISSING] =
        "Your art has no picture for some parts of a map. What then?\n"
        "• HD Redrawn as is: the HD picture, in its own size\n"
        "• Half size: the HD picture, smaller, so it fits better",
    [R_PXGRID] =
        "How do heroes move in Pixel mode?\n"
        "• Sharp: from pixel to pixel, as in an old game\n"
        "• Smooth: also between the pixels",
    [R_PXZOOM] =
        "How much of the map do you see in Pixel mode?\n"
        "• Off: every pixel is the same size\n"
        "• 1.25x or 1.5x: more of the map, less even pixels",
    [R_PXPERFECT] =
        "Should every pixel have the same size?\n"
        "• On: each pixel is made of the same number of screen dots\n"
        "• Things look a little smaller, and you see more at the edges\n"
        "• Needs a window of 1280x768 or larger\n"
        "• Off: Pixel Mode uses the Picture size from Display\n"
        "Only in Pixel Mode. HD Redrawn keeps Display's Picture size.",
    [R_PXCOLOURS] =
        "Which colours should the pixel art have?\n"
        "• i-mode: the old colours from 2010\n"
        "• HD Redrawn: the colours of the new game\n"
        "Example: the black mage's robe turns blue.",
    [R_PXVARIANTS] =
        "Some art has its own pictures for one single map.\n"
        "• On: they are used on that map\n"
        "• Off: every map uses the shared pictures\n"
        "• You see it on the next map",
    [R_MSTYLE] =
        "How do the menu windows look?\n"
        "• HD Redrawn: the game's own windows\n"
        "• i-mode thin: blue, with a thin frame\n"
        "• i-mode thick: with a thick frame",
    [R_FONT] =
        "Which letters does the game use?\n"
        "• Game: its own\n"
        "• Custom: the ones you imported\n"
        "• If yours has no such letter, the game's is used",
    [R_CUI] =
        "Do you play with a controller, keys or touch?\n"
        "• Off: always the look for touch\n"
        "• Auto: it changes with what you use\n"
        "• On: always the look with button pictures\n"
        "Example: with Auto, touch the screen and the look changes.",
    [R_GLYPH] =
        "Which button pictures do you want to see?\n"
        "• Auto: the ones of the controller you use\n"
        "• Xbox, PlayStation, Nintendo or Keyboard: always these",
    [R_WINPOP] =
        "What colour are the menus?\n"
        "• Move red, green and blue\n"
        "• Reset brings back the blue from the start\n"
        "Example: a lot of red and no green or blue: red menus!",
    [R_BWIDTH] =
        "How wide are the windows in a battle?\n"
        "• Compact: in the middle\n"
        "• Full: to the edges of the screen",
    [R_DWIDTH] =
        "How wide are the windows when somebody talks?\n"
        "• Compact: in the middle\n"
        "• Full: to the edges of the screen",
    [R_BPOS] =
        "Where are the windows in a battle?\n"
        "• Standard: the usual place\n"
        "• Lower: closer to the bottom",
    [R_DPOS] =
        "Where are the windows when somebody talks?\n"
        "• Standard: the usual place\n"
        "• Lower: closer to the bottom",
    [R_BSIZE] =
        "How big are the windows in a battle?\n"
        "• Standard: the usual size\n"
        "• Large: easier to read",
    [R_DSIZE] =
        "How big are the windows when somebody talks?\n"
        "• Standard: the usual size\n"
        "• Large: easier to read",
    [R_MMPLACE] =
        "Where do you want the mini map?\n"
        "• Standard: the usual place\n"
        "• Or pick one of the four corners\n"
        "• With touch controls: only the two upper corners\n"
        "You see it on the world map.",
    [R_MMSIZE] =
        "How big is the mini map?\n"
        "• 75%: smaller, you see more around it\n"
        "• 100%: the usual size\n"
        "• 125% and 150%: easier to read",
    [R_MMAREA] =
        "How far out is the mini map?\n"
        "• 4:3: closer to the middle\n"
        "• 16:9: the usual place\n"
        "• Full width: at the edge of a very wide screen\n"
        "Only the mini map moves.",
    [R_BSTSHOW] =
        "Which monsters does your bestiary show?\n"
        "• Defeated: the ones you have beaten\n"
        "• Met: the ones you have met\n"
        "• Met + story: also those your save's story proves\n"
        "• All: every monster of the game\n"
        "White names count for you, gray ones are only shown. You can change it at any time: your list stays the same.\n"
        "With All you can mark a monster as defeated yourself.",
    [R_BSTUNDO] =
        "Brings back what Reset bestiary took.\n"
        "• The monsters you met, how often you beat them, and your own marks\n"
        "• What you met since the reset stays, and the counts are added up",
    [R_BSTNOTE] =
        "Do you want to hear about new monsters?\n"
        "• On: after a battle, a line at the top names them\n"
        "• Off: no line\n"
        "Your bestiary fills up in both cases.",
    [R_BSTRESET] =
        "Start your bestiary from zero.\n"
        "• All the monsters you met are ??? again\n"
        "• It is one bestiary for all your saves\n"
        "• In a Rift, only that Rift's bestiary is emptied\n"
        "It asks you first, and you can undo it.",
    [R_MFACES] =
        "How do you want to see the heroes in the menus?\n"
        "• Sprites: You see the game's small sprites\n"
        "• Pixel art: You see their faces in pixel art\n"
        "• HD art: You see their faces in smooth, detailed art\n"
        "The faces need an art pack with face pictures\n"
        "and the controller look.",
    [R_MTEXT] =
        "How should the words appear when someone talks?\n"
        "• Instant: You see all the words at once\n"
        "• Slow, Normal, Fast: The words appear one letter at a time\n"
        "If you don't want to wait, tap or press once to see the whole page. Do it again to go on.\n"
        "Questions always appear all at once.",
    [R_DFACES] =
        "Do you want to see the face of the person who is talking?\n"
        "• Small: The face fits inside the window\n"
        "• Medium: The face is a little taller than the window\n"
        "• Large: The face is a lot taller than the window\n"
        "• Off: You don't see a face when someone talks\n"
        "You need an art pack with face pictures for this.",
    [R_TNAME] =
        "Where should the speaker's name go?\n"
        "• Own box: The name has its own small box above the window\n"
        "• Inside: The name is the first line inside the window\n"
        "With Inside, you can also pick how tall the window is.",
    [R_TPLACE] =
        "Where should the face go?\n"
        "• Inside: The face is inside the window\n"
        "• Outside: The face sticks out on the left of the window\n"
        "You need an art pack with face pictures for this.",
    [R_THEIGHT] =
        "How tall should the window be when someone talks?\n"
        "• Low: A short window, so you can see more of the game\n"
        "• Middle: The lines have the normal space between them\n"
        "• High: A tall window with extra space around the text",  /* (with the name in its own box the row is grey, and row_off's line above this says why) */
    [R_REMAP] =
        "Do you want other buttons?\n"
        "• Pick what you want to do, then press the new button\n"
        "• It works for the controller and for the keyboard\n"
        "• Walking or Battle in front: it counts only there\n"
#ifdef __ANDROID__
        "• The gamepad's Back button always opens this menu\n"
#else
        "• F1 always opens this menu\n"
#endif
        "Example: give A's job to B. Then A gets B's old job.",
    [R_DEADZONE] =
        "Do your heroes walk when you don't touch the stick?\n"
        "• Higher: you have to push the stick further\n"
        "• Lower: a small push is enough\n"
        "Example: an old stick that never stands still? Go higher.",
    [R_FF] =
        "How fast is fast-forward?\n"
        "• 2x, 3x or 4x\n"
        "Example: hold the right trigger in a long scene you know.",
    [R_FFMODE] =
        "Do you have to hold the button?\n"
        "• Hold: fast as long as you hold it\n"
        "• Toggle: press once for fast, once more for normal\n"
        "• Opening this menu always stops it",
    [R_TOUCH] =
        "Do you want buttons on the screen?\n"
        "• Off: no\n"
        "• Auto: yes, until you use a controller\n"
        "• Always: yes, all the time\n"
        "Example: hold the button with three lines to move them.",
    [R_TSIZE] =
        "How big are the buttons on the screen?\n"
        "• Bigger: easier to hit\n"
        "• Smaller: you see more of the game",
    [R_TMOVE] =
        "How do you walk with your thumb?\n"
        "• Stick: push it where you want to go\n"
        "• D-pad: four buttons\n"
        "Example: put your thumb between two buttons to go diagonally.",
    [R_TBATTLE] =
        "Which buttons stay on the screen in a battle?\n"
        "• Auto: the ones you need, you tap the rest\n"
        "• All: every button. The battle has the controller look\n"
        "Example: you play with your thumbs on the buttons? Choose All.",
    [R_TMENUS] =
        "Which buttons stay on the screen in the menus?\n"
        "• Auto: only the ones you need, in a row under the menu\n"
        "• All: A, B, X and Y on every page\n"
        "Example: you tap the menu's rows with a finger? Keep Auto.",
    [R_VOLUME] =
        "How loud is the game?\n"
        "• It changes everything: music and sounds\n"
        "• Only the music? See Config in the game's own menu",
    [R_SOUNDS] =
        "Do you want a sound when you move in a menu?\n"
        "• On: yes\n"
        "• Off: no",
    [R_MUSRES] =
        "What does the music do after a battle?\n"
        "• Continue: it goes on where it stopped\n"
        "• Restart: it starts again from the beginning",
#ifdef __ANDROID__
    [R_PAUSE] =
        "You use another app. What does the game do?\n"
        "• It always waits when you can't see it\n"
        "• On: it also waits when you use the other app next to it\n"
        "• Off: it goes on as long as you see it\n"
        "Example: two apps share your screen. With Off, the game goes on.",
#else
    [R_PAUSE] =
        "You click on another window. What does the game do?\n"
        "• On: it waits for you, without sound\n"
        "• Off: it goes on\n"
        "• A minimized game always waits",
#endif
};
