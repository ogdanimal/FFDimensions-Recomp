/* fjoptions.h: Dimensional Job Fiesta's run options as a list. */
#include "fjoptions.h"
#include <stdio.h>
#include <string.h>

typedef struct { const char *name; int n; const char *value[15]; const char *help; } opt_t;
#define NUMBER 101  /* 0 normal, 1 none, 2 .. 100 = 1 .. 99 */
#define ONOFF 2, {"Off", "On"}
#define ALLOW 2, {"Not allowed", "Allowed"}
#define RATES 9, {"Off", "0.5x", "1x", "1.5x", "2x", "2.5x", "3x", "3.5x", "4x"}
#define REWARDS 15, {"Off", "0.5x", "1x", "1.5x", "2x", "2.5x", "3x", "3.5x", "4x", "5x", "6x", "8x", "10x", "12x", "16x"}  /* rewardrate.h */
#define LOOTS 13, {"1x", "1.25x", "1.5x", "1.75x", "2x", "2.25x", "2.5x", "2.75x", "3x", "3.25x", "3.5x", "3.75x", "4x"}
static const opt_t k_opt[FO_COUNT] = {
    [FO_DRAW] = {"Job draw", 3, {"On", "Off", "Own choice"}, NULL},
    [FO_CROSS] = {"Jobs from both sides", ONOFF, "Light and Dark can draw each other's jobs."},
    [FO_NJOBS] = {"Number of jobs", 7, {"Jobless only", "1", "2", "3", "4", "5", "6"}, NULL},
    [FO_SET] = {"Job set", 4, {"All jobs", "Classic", "Magic", "No magic"}, NULL},
    [FO_DUP] = {"Same job twice", ONOFF, "On: you can get the same job again. That's harder."},
    [FO_SHARED] = {"One draw for both sides", ONOFF, "On: Light and Dark get the same jobs."},
    [FO_LATE] = {"Late jobs", ONOFF, "On: some jobs come later in the story. Until then, you wait."},
    [FO_REVEAL] = {"Show all jobs at the start", ONOFF, "On: you see all your jobs early, but get them one by one."},
    [FO_JOBLESS] = {"Jobless always allowed", ONOFF, "On: you can go back to Jobless at any time."},
    [FO_RULE] = {"Party rule", 4, {"Every job used", "Any mix", "Fixed per hero", "All on the newest"}, NULL},
    [FO_FORBIDDEN] = {"Forbidden job in the final part", ONOFF, "On: you can't use one of your jobs in the final part."},
    [FO_LAST] = {"Jobs in the final part", 3, {"All", "Choose five", "Random five"}, NULL},
    [FO_SHARE] = {"Share jobs in the final part", 2, {"On", "Off"}, NULL},
    [FO_TOPS] = {"Top job levels", 3, {"Standard", "Shuffled", "Custom"}, NULL},
    [FO_STORY] = {"Points from the story", JP_STORY_COUNT, {"Standard", "None", "Half", "2x", "3x", "4x", "6x", "8x", "12x", "16x", "Shuffled", "Random"}, NULL},
    [FO_MOVEJP] = {"Move job points", ALLOW, "Can you take job points back and give them to another job?"},
    [FO_EXTRAJP] = {"Extra job points", ALLOW, "The cheat that adds job points."},
    [FO_PRESET] = {"Preset", 4, {"Custom", "Light", "Balanced", "Chaos"}, NULL},
    [FO_CHESTS] = {"Chests", 2, {"Standard", "Shuffled"}, "Shuffled: chests and hidden finds of a chapter swap items."},
    [FO_COLLECT] = {"Collectibles", 2, {"Standard", "Shuffled"}, "Shuffled: fangs and Mog coins in other chests of their area."},
    [FO_BOXES] = {"Monster chests", 3, {"Standard", "Shuffled", "Any chest"}, NULL},
    [FO_SHOPS] = {"Weapon and armor shops", 3, {"Standard", "Shuffled", "Wild"}, "Shuffled: in the same chapter. Wild: one chapter further too."},
    [FO_SPELLS] = {"Spell shops", 3, {"Standard", "Shuffled", "Wild"}, "Shuffled: in the same chapter. Wild: one chapter further too."},
    [FO_PRICES] = {"Prices", 3, {"Standard", "Random", "Wild"}, "Random: 50% to 150% of the normal price. Wild: 20% to 400%."},
    [FO_ORDER] = {"Order of the jobs", 2, {"Standard", "Shuffled"}, "Shuffled: the story gives the jobs in another order."},
    [FO_ABILITIES] = {"Abilities of the jobs", 3, {"Standard", "Shuffled", "Wild"}, "Shuffled: at other job levels. Wild: also from other jobs."},
    [FO_GROWTH] = {"Stats of the jobs", 3, {"Standard", "Shuffled", "Wild"}, "Shuffled: similar jobs trade their stats. Wild: any jobs do."},
    [FO_GEAR] = {"Equipment of the jobs", 3, {"Standard", "Shuffled", "Wild"}, "Shuffled: jobs trade weapon types. Wild: armor types too."},
    [FO_FOES] = {"Random encounters", 3, {"Standard", "Shuffled", "Wild"}, NULL},
    [FO_EASYSTART] = {"Easier start", 2, {"On", "Off"}, NULL},
    [FO_BOSSES] = {"Bosses", 4, {"Standard", "Shuffled", "Wide", "Wild"}, NULL},
    [FO_DROPS] = {"Items from monsters", 2, {"Standard", "Shuffled"}, "Shuffled: monsters of similar level swap what they drop."},
    [FO_STEALS] = {"Items to steal", 2, {"Standard", "Shuffled"}, "Shuffled: monsters of similar level swap what you can steal."},
    [FO_EXP] = {"EXP", REWARDS, "Experience points from battles."},
    [FO_GIL] = {"Gil", REWARDS, "Gil from battles."},
    [FO_AP] = {"AP", REWARDS, "Ability points from battles: up to 999, before bonuses."},
    [FO_DROPRATE] = {"Drop rate", LOOTS, "How often monsters drop an item."},
    [FO_STEALRATE] = {"Steal rate", LOOTS, "How often Steal and Mug get an item."},
    [FO_ENCOUNTERS] = {"Encounters", RATES, "How often monsters attack on the way."},
    [FO_SPEED] = {"Battle speed", 7, {"1x", "1.5x", "2x", "2.5x", "3x", "3.5x", "4x"}, "How fast battles run."},
    [FO_DIFFICULTY] = {"Difficulty", 3, {"Easy", "Normal", "Hard"}, "How strong the monsters are."},
    [FO_FOLLOW] = {"Enemies follow your level", ONOFF, "On: enemies get stronger or weaker with your party's level."},
    [FO_LEVELCAP] = {"Level cap", 3, {"99", "150", "255"}, "The highest level a hero can reach."},
    [FO_RUN] = {"Always sprint", ONOFF, "On: heroes sprint without a button."},
    [FO_INVINCIBLE] = {"Invincible", ONOFF, "On: the heroes take no damage."},
    [FO_REFILL] = {"Refill", ALLOW, "The cheat that fills up HP and MP."},
    [FO_ADDGIL] = {"Add Gil", ALLOW, "The cheat that adds Gil."},
    [FO_SAVES] = {"Saves", NUMBER, {"Normal", "None"}, "How often you can save."},
    [FO_SAVESPER] = {"Saves count for", 2, {"Each chapter", "The whole run"}, "Do you get new saves in each chapter?"},
    [FO_QUICKSAVE] = {"Quick Save", NUMBER, {"Normal", "Off"}, "How often you can load one Quick Save."},
    [FO_CHAPSAVE] = {"Save at the end of a chapter", 2, {"Free", "Counts too"}, "The game asks if you want to save there."},
    [FO_RESTORE] = {"Restore a save backup", 2, {"Allowed", "Locked"}, "Can you get an older save back?"},
    [FO_GAMEOVER] = {"After a Game Over", 2, {"Only my saves", "Back to the last map"}, "What you can load after you lose."},
};
static const uint32_t k_set[4] = {FJ_ALL_JOBS, FJ_CLASSIC, FJ_MAGIC, FJ_NO_MAGIC};
static const char *const k_set_help[4] = {"Every job of the side can be drawn.", "Warrior, Monk, Thief, White Mage, Black Mage and Red Mage.",
                                          "White, Black, Red Mage, Summoner, Bard, Memorist, Seer, Magus.", "Every job except those of the magic set."};
static const char *const k_rule_help[4] = {"Use every job before you take one twice. Only a reminder.", "The heroes can take any of the drawn jobs.",
                                           "Each hero gets one job of the draw and keeps it.", "All heroes take the newest job of the draw."};

int fo_page(int o) { return o < FO_TOPS ? FOP_JOBS : o < FO_PRESET ? FOP_POINTS : o < FO_EXP ? FOP_RANDOM : o < FO_SAVES ? FOP_RULES : FOP_SAVING; }
int fo_number(int o) { return k_opt[o].n == NUMBER; }
const char *fo_name(int o) { return k_opt[o].name; }
int fo_picks(const fj_settings_t *s, int o) { return o == FO_SET && s->nodraw == FJ_OWN_CHOICE; }

static uint32_t *field(fj_settings_t *s, int o) {
    switch (o) {
    case FO_DRAW: return &s->nodraw;
    case FO_CROSS: return &s->cross;
    case FO_NJOBS: return &s->njobs;
    case FO_SET: return &s->jobs;
    case FO_DUP: return &s->dup;
    case FO_SHARED: return &s->shared;
    case FO_LATE: return &s->late;
    case FO_REVEAL: return &s->reveal;
    case FO_JOBLESS: return &s->freelancer;
    case FO_RULE: return &s->rule;
    case FO_FORBIDDEN: return &s->forbidden;
    case FO_LAST: return &s->last;
    case FO_SHARE: return &s->split;
    case FO_TOPS: return &s->tops;
    case FO_STORY: return &s->story;
    case FO_MOVEJP: return &s->movejp;
    case FO_EXTRAJP: return &s->extrajp;
    case FO_PRESET: return &s->preset;
    case FO_ORDER: return &s->order;
    case FO_ABILITIES: return &s->abils;
    case FO_GROWTH: return &s->growth;
    case FO_GEAR: return &s->gear;
    case FO_FOES: return &s->foes;
    case FO_EASYSTART: return &s->hardstart;
    case FO_BOSSES: return &s->bosses;
    case FO_DROPS: return &s->drops;
    case FO_STEALS: return &s->steals;
    case FO_CHESTS: return &s->chests;
    case FO_COLLECT: return &s->collect;
    case FO_BOXES: return &s->boxes;
    case FO_SHOPS: return &s->shops;
    case FO_SPELLS: return &s->spells;
    case FO_PRICES: return &s->prices;
    case FO_EXP: return &s->exp;
    case FO_GIL: return &s->gil;
    case FO_AP: return &s->ap;
    case FO_STEALRATE: return &s->stealrate;
    case FO_ENCOUNTERS: return &s->encounters;
    case FO_SPEED: return &s->speed;
    case FO_DIFFICULTY: return &s->difficulty;
    case FO_FOLLOW: return &s->follow;
    case FO_LEVELCAP: return &s->levelcap;
    case FO_RUN: return &s->run;
    case FO_INVINCIBLE: return &s->invincible;
    case FO_REFILL: return &s->refill;
    case FO_ADDGIL: return &s->addgil;
    case FO_SAVES: return &s->saves;
    case FO_SAVESPER: return &s->savesper;
    case FO_QUICKSAVE: return &s->quicksave;
    case FO_CHAPSAVE: return &s->chapsave;
    case FO_RESTORE: return &s->restore;
    default: return &s->gameover;
    }
}
static int get(const fj_settings_t *s, int o) {  /* the value's index in the list */
    if (o == FO_DROPRATE) return (int)fj_droprate(s);
    uint32_t v = *field((fj_settings_t *)s, o);
    if (o == FO_SET) { for (int i = 0; i < 4; i++) if (k_set[i] == v) return i; return 0; }
    return (int)v;
}
static void set(fj_settings_t *s, int o, int i) { 
    if (o == FO_DRAW) {  /* own choice begins with the classic jobs; the draw's job set starts over after it */
        if (i == FJ_OWN_CHOICE && s->nodraw != FJ_OWN_CHOICE) s->jobs = FJ_CLASSIC;
        if (i != FJ_OWN_CHOICE && s->nodraw == FJ_OWN_CHOICE) s->jobs = FJ_ALL_JOBS;
    }
    if (o == FO_TOPS && i == FJ_TOPS_OWN) {  /* the own levels begin with 15 for all: 20 for all would be the standard */
        int low = 0;
        for (int k = 0; k < (int)sizeof s->top; k++) low |= s->top[k] != JP_TOP;
        if (!low) memset(s->top, 15, sizeof s->top);
    }
    if (o == FO_DROPRATE) { fj_droprate_set(s, (uint32_t)i); return; }
    *field(s, o) = o == FO_SET ? k_set[i] : (uint32_t)i;
 }

const char *fo_value(const fj_settings_t *s, int o) {
    fj_settings_t n = *s;
    fj_normal(&n);
    if (o == FO_SET && n.nodraw == FJ_OWN_CHOICE) {
        static char t[24];
        snprintf(t, sizeof t, "%d picked", fj_jobs_count(n.jobs));
        return t;
    }
    if (o > FO_PRESET && fo_page(o) == FOP_RANDOM) fj_shuffle(s, &n);  /* under a preset: what it does */
    int i = get(&n, o);
    if (fo_number(o) && i > 1 && i < NUMBER) {  /* (each number keeps its place: two values can be compared) */
        static char num[2][NUMBER][12];
        char *t = num[o == FO_QUICKSAVE][i];
        snprintf(t, sizeof num[0][0], o != FO_QUICKSAVE ? "%d" : i == 2 ? "%d time" : "%d times", i - 1);
        return t;
    }
    return i >= 0 && i < k_opt[o].n ? k_opt[o].value[i] : "?";
}
const char *fo_grey(const fj_settings_t *s, int o) {
    if (o == FO_SAVESPER && s->saves < 2) return "Only with a number of saves.";
    if ((o == FO_CHAPSAVE && !s->saves) || (o == FO_GAMEOVER && !s->saves && !s->quicksave)) return "Only when saves are limited.";
    if (o == FO_ORDER && !s->nodraw) return "Not with a job draw: there the code gives the jobs.";
    if (o > FO_PRESET && fo_page(o) == FOP_RANDOM && s->preset) return "The preset sets this. \"Custom\" lets you choose.";
    if (o == FO_EASYSTART && s->foes != 2) return "Only with Random encounters on Wild.";
    if (o >= FO_ABILITIES && o <= FO_GEAR && !s->nodraw && !s->njobs) return "Nobody gets a job: number of jobs is \"Jobless only\".";
    if (o == FO_COLLECT && !s->chests) return "Needs Chests on Shuffled.";
    if (s->nodraw == FJ_OWN_CHOICE ? o > FO_CROSS && o <= FO_SHARE && o != FO_SET && o != FO_JOBLESS && o != FO_RULE : s->nodraw && o > FO_CROSS && o <= FO_SHARE) return "Needs the job draw.";
    if (!s->nodraw && !s->njobs && o <= FO_SHARE && o != FO_DRAW && o != FO_NJOBS) return "Nobody gets a job: number of jobs is \"Jobless only\".";
    if (o >= FO_TOPS && o <= FO_EXTRAJP && !s->nodraw && !s->njobs) return "Nobody gets a job: number of jobs is \"Jobless only\".";
    if (o == FO_FORBIDDEN) {
        fj_settings_t n = *s;
        fj_normal(&n);
        if (n.njobs == 1) return "Needs two jobs or more: the only job would be forbidden.";
        if (n.rule == FJ_RULE_NEWEST) return "Not with \"All on the newest\": that job could be forbidden.";
    }
    if (o == FO_LAST || o == FO_SHARE) {
        fj_settings_t n = *s;
        fj_normal(&n);
        if (n.rule == FJ_RULE_FIXED || n.rule == FJ_RULE_NEWEST) return "The party rule already says which job a hero takes.";
        if (o == FO_SHARE) return n.shared ? "Both sides have the same jobs already: one draw for both." : NULL;
        if (n.njobs < 3) return "Needs three jobs or more for each side.";
        if (n.shared && n.njobs < 6) return "There are only five jobs, so all of them count.";
    }
    return NULL;
}
const char *fo_note(const fj_settings_t *s, int o) {
    fj_settings_t n = *s;
    fj_normal(&n);
    if (o == FO_TOPS && fj_low(&n)) return "Careful: no job can go very high, so this run will be really hard.";
    if (o == FO_BOXES && !n.preset && !n.chests) return "\"Any chest\" needs Chests on Shuffled.";
    if (o == FO_RULE && !n.nodraw && n.njobs > 4) return "Some rules need four jobs or fewer.";
    if (o == FO_RULE && !n.nodraw && n.njobs < 4 && n.rule == FJ_RULE_ANY) return "\"Fixed per hero\" needs four jobs.";
    if (o == FO_GAMEOVER && n.saves == 1 && n.quicksave == 1 && !n.gameover) return n.chapsave ? "Game Over ends this run." : "You can only go back to the end of a chapter.";
    return NULL;
}
const char *fo_help(const fj_settings_t *s, int o) {
    fj_settings_t n = *s;
    fj_normal(&n);
    if (o == FO_PRESET) return n.preset == 1 ? "Light: chests, shops and spells. Good for a first run." : n.preset == 2 ? "Balanced: a bit of everything, but not bosses or equipment." :
                               n.preset ? "Chaos: everything at its wildest, bosses too. Very hard!" : "Custom: choose what is shuffled.";
    if (o > FO_PRESET && fo_page(o) == FOP_RANDOM) fj_shuffle(s, &n);  /* under a preset: what it does */
    if (o == FO_TOPS) return n.tops == FJ_TOPS_SHUFFLED ? "Luck decides how high each job can go." : n.tops ? "You decide how high each job can go. Open this to set it." : "Every job can go up to level 20.";
    if (o == FO_STORY) return n.story == JP_STORY_STANDARD ? "The story gives job points like in the original game." : n.story == JP_STORY_NONE ? "The story gives no job points." :
                              n.story == JP_STORY_HALF ? "The story gives half as many job points." : n.story == JP_STORY_SHUFFLED ? "You get the same total, but each gift is bigger or smaller." :
                              n.story == JP_STORY_RANDOM ? "Each gift can be anything from one point to twice as many." : "The story gives more job points.";
    if (o == FO_EASYSTART) return n.hardstart ? "Off: strong groups can show up right at the start." : "On: no super strong monsters before your first jobs.";
    if (o == FO_BOXES) return n.boxes == 1 ? "Monster chests of the same chapter trade places." : n.boxes ? "A monster can wait in normal chests too." : "Monster chests are where they always are.";
    if (o == FO_FOES) return n.foes == 1 ? "Other monsters of the same chapter, about as strong." : n.foes ? "Other monsters of the same chapter, weaker or stronger." : "You meet the same monsters as always.";
    if (o == FO_BOSSES) return n.bosses == 1 ? "Shuffled: bosses of about the same level trade places." : n.bosses == 2 ? "Wide: the ending's bosses trade too." :
                               n.bosses ? "Wild: all of them trade places, the summons too." : "Every boss is where the story has it.";
    if (o == FO_LAST) return n.last == FJ_LAST_CHOOSE ? "When Light and Dark join, you choose five jobs." : n.last == FJ_LAST_RANDOM ? "When Light and Dark join, the code picks five jobs." :
                                 "Every job of the run, also once Light and Dark join.";
    if (o == FO_SHARE) return n.split ? "Off: each side keeps its own jobs, even when they join." : "On: when they join, each side can use the other's jobs too.";
    if (o == FO_DRAW) return n.nodraw == FJ_OWN_CHOICE ? "Own choice: pick the jobs yourself, one or more (Job set)." : n.nodraw ? "Off: the story gives you the jobs. Other options still count." : "On: the code draws the jobs.";
    if (o == FO_NJOBS) return n.njobs ? "Each side: one in the Prologue, one more with each chapter." : "Everyone stays Jobless for the whole game.";
    if (fo_picks(&n, o)) return "Open this to pick them. The story gives you each one later.";
    if (o == FO_SET) return k_set_help[get(&n, o)];
    if (o == FO_RULE && n.nodraw == FJ_ANY_JOB) return "Any mix: each hero takes any job you have.";
    if (o == FO_RULE) return k_rule_help[get(&n, o)];
    if (o == FO_LATE && n.cross && n.late) return "A slot can stay without a job for long.";
    if (o == FO_EXP && !n.exp) return "No levels from battles.";
    return k_opt[o].help;
}

/* the text of "More info": one short line, a bullet for each value, one example. Easy words (the owner's rule); fourjob-test checks the form */
static const char *const k_more[FO_COUNT] = {
    [FO_DRAW] = "Who picks your jobs?\n"
        "• On: luck picks a few, and you only use those\n"
        "• Own choice: you pick them\n"
        "• Off: like in the normal game, the story gives you the jobs\n"
        "Example: On could give you Thief, Monk, Bard and Dragoon.",
    [FO_CROSS] = "Light and Dark heroes normally have different late jobs.\n"
        "• Off: each side has its own jobs\n"
        "• On: they can get each other's jobs too\n"
        "Example: Sol is a Light hero. With On, he can be a Ranger.",
    [FO_NJOBS] = "How many jobs does each side get?\n"
        "• The first one comes in the Prologue\n"
        "• You get one more in every chapter\n"
        "• Jobless only: you never get a job\n"
        "Example: with 4, you get your last job in Chapter 3.",
    [FO_SET] = "Which jobs can you get?\n"
        "• All jobs: luck can pick any job\n"
        "• Classic: the six oldest ones, like Warrior and Thief\n"
        "• Magic: only jobs with magic or songs\n"
        "• No magic: only the other jobs\n"
        "Example: with Magic, you could get White Mage and Bard.",
    [FO_DUP] = "Can you get the same job again?\n"
        "• Off: every job is a different one\n"
        "• On: you can get one two times. That's harder!\n"
        "Example: Thief, Monk, Thief. That's only two different jobs.",
    [FO_SHARED] = "Do Light and Dark get the same jobs?\n"
        "• Off: each side gets its own\n"
        "• On: both get the same ones, always jobs from the Prologue\n"
        "• With Jobs from both sides: later jobs can come too\n"
        "Example: Light gets a Monk. Then Dark gets a Monk too.",
    [FO_LATE] = "Can you get a job that's too early for the story?\n"
        "• Off: you can use every new job right away\n"
        "• On: some jobs make you wait\n"
        "Example: you get Paladin in Chapter 1, but have to wait for it until Chapter 4.",
    [FO_REVEAL] = "Do you want to know your jobs early?\n"
        "• Off: every new job is a surprise\n"
        "• On: you see all of them right away\n"
        "• You still get them one by one\n"
        "Example: with On, you know that a Bard comes later.",
    [FO_JOBLESS] = "Can heroes go back to having no job?\n"
        "• Off: no, they keep a job\n"
        "• On: yes, any time\n"
        "Example: a Jobless hero can wear every weapon and armor.",
    [FO_RULE] = "Who can take which job?\n"
        "• Any mix: everybody takes what they like\n"
        "• Every job used: the game reminds you to use them all\n"
        "• Fixed per hero: one hero, one job, forever\n"
        "• All on the newest: everybody takes your newest job\n"
        "Example: your newest job is Black Mage. Now all four are Black Mages!",
    [FO_FORBIDDEN] = "Do you lose a job near the end?\n"
        "• Off: you keep all your jobs\n"
        "• On: each side loses one. Luck picks which\n"
        "Example: no more White Mage in the final part. How will you heal?",
    [FO_LAST] = "Near the end, Light and Dark fight together.\n"
        "• All: you keep all your jobs\n"
        "• Choose five: you pick five of them\n"
        "• Random five: luck picks five\n"
        "Example: you have eight jobs and keep your best five.",
    [FO_SHARE] = "Near the end, Light and Dark fight together.\n"
        "• On: they can use each other's jobs\n"
        "• Off: each side keeps its own\n"
        "• Late jobs need \"Jobs from both sides\" too\n"
        "Example: Dark has a Monk. With On, Sarah can be one too.",
    [FO_TOPS] = "How high can each job go?\n"
        "• Standard: up to level 20\n"
        "• Shuffled: luck picks a top level for each job\n"
        "• Custom: you pick it for each job\n"
        "• Some extras need a job at level 20\n"
        "Example: Dragoon stops at level 3. Thief goes up to 20!",
    [FO_STORY] = "How many job points does the story give you?\n"
        "• None: no points at all\n"
        "• Half or 2x and more: fewer or more points\n"
        "• Shuffled: the same total, but gifts are bigger or smaller\n"
        "• Random: each gift is a surprise\n"
        "Example: a gift has 5 points. With 2x, you get 10.",
    [FO_MOVEJP] = "Can you take back job points and use them again?\n"
        "• Not allowed: a point stays where you put it\n"
        "• Allowed: go to Job points in the settings, under Game\n"
        "• Only points for levels a job hasn't reached yet\n"
        "Example: take 2 points from Monk and give them to Bard.",
    [FO_EXTRAJP] = "A cheat that gives you job points.\n"
        "• Not allowed: you can't use it\n"
        "• Allowed: go to Job points in the settings, under Game\n"
        "Example: add 10 points and raise your favorite job.",
    [FO_PRESET] = "Ready-made mixes. Just pick one!\n"
        "• Light: a few things change. Good for the first time\n"
        "• Balanced: a lot changes, but not the bosses\n"
        "• Chaos: everything changes. Very hard!\n"
        "• Custom: you choose everything\n"
        "Example: play Light first, and Chaos later.",
    [FO_CHESTS] = "What's in the treasure chests?\n"
        "• Standard: the same as always\n"
        "• Shuffled: chests swap what's inside\n"
        "• Only with chests of the same chapter\n"
        "Example: there was a Potion in it. Now it's a sword!",
    [FO_COLLECT] = "Where are the fangs and Mog coins?\n"
        "• Standard: where they always are\n"
        "• Shuffled: in other chests of the same area\n"
        "• None of them get lost\n"
        "Example: open every chest. One could have a Mog coin!",
    [FO_BOXES] = "Some chests have a monster inside.\n"
        "• Standard: they are where they always are\n"
        "• Shuffled: they swap places\n"
        "• Any chest: normal chests can have a monster too\n"
        "• Any chest only works when Chests is on Shuffled\n"
        "• Only in the same chapter\n"
        "Example: a small chest in a cave, and a monster jumps out!",
    [FO_SHOPS] = "What can you buy?\n"
        "• Standard: the same as always\n"
        "• Shuffled: shops in the same chapter swap what they sell\n"
        "• Wild: also with the chapter before and the one after\n"
        "• Potions and other items stay the same\n"
        "• Jobs from both sides: Light shops can get dark swords\n"
        "Example: on Wild, a strong sword can be sold one chapter early!",
    [FO_SPELLS] = "Which spells can you buy?\n"
        "• Standard: the same as always\n"
        "• Shuffled: shops in the same chapter swap their spells\n"
        "• Wild: also with the chapter before and the one after\n"
        "• The first strong spells, like Fira, stay where they are\n"
        "Example: Sleep isn't in its old shop. Look in the next one!",
    [FO_PRICES] = "How much do things cost?\n"
        "• Standard: the same as always\n"
        "• Random: a bit more or a bit less\n"
        "• Wild: super cheap or super expensive\n"
        "Example: a sword costs 100 Gil. On Wild, it can cost 20 or 400!",
    [FO_ORDER] = "When does the story give you new jobs?\n"
        "• Standard: in the normal order\n"
        "• Shuffled: in a new order\n"
        "• The first seven jobs stay the same\n"
        "Example: the Dragoon comes first. Now it could be the Memorist.",
    [FO_ABILITIES] = "What can a job learn?\n"
        "• Standard: the same as always\n"
        "• Shuffled: the same things, but earlier or later\n"
        "• Wild: also things from other jobs\n"
        "Example: on Wild, a Monk could learn a Thief's trick.",
    [FO_GROWTH] = "How strong or fast is a job?\n"
        "• Standard: the same as always\n"
        "• Shuffled: jobs that are alike swap\n"
        "• Wild: very different jobs swap too\n"
        "Example: on Wild, a White Mage could hit like a Warrior!",
    [FO_GEAR] = "What can a job wear?\n"
        "• Standard: the same as always\n"
        "• Shuffled: jobs that are alike swap weapons\n"
        "• Wild: all jobs swap weapons and armor\n"
        "Example: on Wild, a Black Mage could fight with an axe!",
    [FO_FOES] = "Which monsters do you meet?\n"
        "• Standard: the same as always\n"
        "• Shuffled: others that are just as strong\n"
        "• Wild: also much weaker or stronger ones\n"
        "• Only monsters of the same chapter\n"
        "Example: on Wild, a really strong one can come early. Run!",
    [FO_EASYSTART] = "Helps you at the beginning.\n"
        "• On: no super strong monsters before your first jobs\n"
        "• Off: they can come right away\n"
        "• Only works with Random encounters on Wild\n"
        "• The preset Chaos turns it off\n"
        "Example: your first time on Wild? Leave it on.",
    [FO_BOSSES] = "Do bosses swap places?\n"
        "• Standard: no\n"
        "• Shuffled: yes, with bosses of about the same level\n"
        "• Wide: the four bosses of the ending join in too\n"
        "• Wild: the summons too, like Shiva\n"
        "• They get as strong as the old boss\n"
        "Example: you look for Shiva, but a Weresoldier is there!",
    [FO_DROPS] = "What do monsters leave behind?\n"
        "• Standard: the same as always\n"
        "• Shuffled: monsters swap their items\n"
        "• Bosses don't\n"
        "Example: a Goblin leaves something you've never seen on it.",
    [FO_STEALS] = "What can you steal from monsters?\n"
        "• Standard: the same as always\n"
        "• Shuffled: monsters swap their items\n"
        "• Bosses don't\n"
        "Example: try to steal from everybody again!",
    [FO_EXP] = "You need EXP to level up.\n"
        "• 1x: the same as always\n"
        "• More: you level up faster\n"
        "• Less: you level up slower\n"
        "• Off: you never level up in battles\n"
        "Example: 2x gives you 200 EXP and not 100.",
    [FO_GIL] = "Gil is your money.\n"
        "• 1x: the same as always\n"
        "• More: you get rich faster\n"
        "• Less: you have to save up\n"
        "• Off: no Gil from battles\n"
        "Example: 2x gives you 200 Gil and not 100.",
    [FO_AP] = "Jobs need AP to learn new things.\n"
        "• 1x: the same as always\n"
        "• More: jobs learn faster\n"
        "• Less: jobs learn slower\n"
        "• Off: jobs learn nothing in battles\n"
        "Example: 2x gives you 20 AP and not 10.",
    [FO_DROPRATE] = "How often do monsters drop an item?\n"
        "• 1x: the same as always\n"
        "• More: you get items more often\n"
        "• One monster still drops only one item\n"
        "• Some monsters never drop anything\n"
        "Example: with 2x, 4 drops in 100 fights become 8.",
    [FO_STEALRATE] = "How often do Steal and Mug get an item?\n"
        "• 1x: the same as always\n"
        "• More: it works more often\n"
        "• You can steal only one item from each monster\n"
        "• Stealing Gil stays the same\n"
        "Example: with 1.5x, 50 of 100 tries become 75.",
    [FO_ENCOUNTERS] = "How often do monsters attack you?\n"
        "• 1x: the same as always\n"
        "• More: more fights\n"
        "• Less: fewer fights, but also less EXP\n"
        "• Off: no monsters attack you on the way\n"
        "Example: with 0.5x, you only get about half the fights.",
    [FO_SPEED] = "How fast are the battles?\n"
        "• 1x: the same as always\n"
        "• More: everything is faster, the monsters too\n"
        "Example: with 2x, a battle takes half as long.",
    [FO_DIFFICULTY] = "How strong are the monsters?\n"
        "• Easy: they are weaker\n"
        "• Normal: the same as always\n"
        "• Hard: they are stronger\n"
        "Example: on Hard, a boss has more HP and hits harder.",
    [FO_FOLLOW] = "Do monsters get stronger with you?\n"
        "• Off: no, they stay the same\n"
        "• On: yes, and weaker if you're weak\n"
        "Example: you trained a lot. The next boss did too!",
    [FO_LEVELCAP] = "How high can your level get?\n"
        "• 99: the same as always\n"
        "• 150 or 255: you can go higher\n"
        "Example: with 255, you still get stronger after level 99.",
    [FO_RUN] = "Do your heroes sprint all the time?\n"
        "• Sprint: walk twice as fast\n"
        "• Off: only when you hold the button\n"
        "• On: always\n"
        "Example: with On, big towns are quicker to cross.",
    [FO_INVINCIBLE] = "Can monsters hurt you?\n"
        "• Off: yes\n"
        "• On: no, you never lose HP in battles\n"
        "• You still lose the few fights the story wants you to lose\n"
        "Example: turn it on if you just want to look around.",
    [FO_REFILL] = "A cheat that fills up your HP and MP.\n"
        "• Not allowed: you can't use it\n"
        "• Allowed: it's in the settings, under Cheats\n"
        "Example: fill up before a big boss.",
    [FO_ADDGIL] = "A cheat that gives you money.\n"
        "• Not allowed: you can't use it\n"
        "• Allowed: it's in the settings, under Cheats\n"
        "Example: you get 10,000 Gil every time.",
    [FO_SAVES] = "How often can you save?\n"
        "• Normal: as often as you like\n"
        "• None: you can't save\n"
        "• A number: that many saves, then no more\n"
        "• The save after the ending is always free\n"
        "Example: with 3, you get three new saves in every chapter.",
    [FO_SAVESPER] = "Do you get new saves in each chapter?\n"
        "• Each chapter: yes, the count starts again\n"
        "• The whole run: no, the number is for everything\n"
        "Example: 10 for the whole run must last to the end.",
    [FO_QUICKSAVE] = "How often can you load one Quick Save?\n"
        "• Normal: as often as you like\n"
        "• Off: there is no Quick Save\n"
        "• 1 time: you can load it once, then it's gone\n"
        "• A new Quick Save starts the count again\n"
        "Example: with 1 time, you get one more try at a boss.",
    [FO_CHAPSAVE] = "Does the save at the end of a chapter count?\n"
        "• Free: it doesn't use up a save\n"
        "• Counts too: it uses up one of your saves\n"
        "Example: no saves left? With Free, you can still save there.",
    [FO_RESTORE] = "Can you get an older save back?\n"
        "• Allowed: yes, in the settings\n"
        "• Locked: no, not in this run\n"
        "Example: you saved too early. With Locked, it stays that way.",
    [FO_GAMEOVER] = "What can you load after you lose?\n"
        "• Only my saves: your saves and your Quick Save\n"
        "• Back to the last map: also where you last entered a map\n"
        "Example: you lose to a boss. With Back to the last map, you can walk in and try again.",
};
const char *fo_more(int o) { return k_more[o]; }

int fo_shown(int o, fo_plays_fn plays) {
    for (int i = 0; i < k_opt[o].n; i++) {
        fj_settings_t s, d;
        fj_defaults(&d);
        if (o == FO_ORDER) d.nodraw = FJ_ANY_JOB;  /* (counts only without a draw) */
        if (o == FO_EASYSTART) d.foes = 2;         /* (only then) */
        if (o == FO_SAVESPER || o == FO_CHAPSAVE || o == FO_GAMEOVER) d.saves = 2;  /* (only with a limit) */
        s = d;
        set(&s, o, i);
        if (!fj_same(&s, &d) && plays(&s)) return 1;
    }
    return 0;
}
int fo_step(fj_settings_t *s, int o, int d, fo_plays_fn plays) {
    if (fo_grey(s, o) || fo_picks(s, o)) return 0;
    const int n = k_opt[o].n;
    fj_settings_t now = *s;
    fj_normal(&now);
    int at = get(&now, o);
    if (fo_number(o) && (d < -1 || d > 1)) {  /* held: up to 99 and down to Normal, not round; long: 5, 10, 15 .. */
        const int five = d < -4 || d > 4, v = at - 1;  /* the number itself, 1 .. 99 */
        int to = d < 0 ? at - 1 : at + 1;
        if (five && v > 0) to = d > 0 ? (v / 5 + 1) * 5 + 1 : v > 5 ? (v - 1) / 5 * 5 + 1 : v > 1 ? 2 : 1;
        if (to >= n) to = n - 1;
        if (to < 0 || to == at) return 0;
        fj_settings_t t = *s;
        set(&t, o, to);
        if (!plays(&t)) return 0;
        *s = t;
        return 1;
    }
    for (int k = 1; k < n; k++) {
        fj_settings_t t = *s, w;
        set(&t, o, (at + (d < 0 ? n - k : k)) % n);
        w = t;
        fj_normal(&w);
        if (get(&w, o) != get(&t, o) || !plays(&w)) continue;  /* (another option takes it back) */
        *s = t;
        return 1;
    }
    return 0;
}

static void add(char *o, size_t n, const char *t) {
    size_t l = strlen(o);
    if (l < n) snprintf(o + l, n - l, "%s%s", l ? ", " : "", t);
}
void fo_text(const fj_settings_t *in, char *o, size_t n) {
    static const char *const set_text[4] = {"", "classic jobs only", "magic jobs only", "no magic jobs"}, *const rule_text[4] = {"every job used", "", "one fixed job per hero", "all on the newest job"};
    fj_settings_t s = *in;
    char t[24];
    fj_normal(&s);
    o[0] = 0;
    if (s.nodraw == FJ_ANY_JOB && !fj_shuffles(&s)) add(o, n, "no job draw");
    if (s.nodraw == FJ_OWN_CHOICE) { snprintf(t, sizeof t, "%d job%s picked", fj_jobs_count(s.jobs), fj_jobs_count(s.jobs) == 1 ? "" : "s"); add(o, n, t); }
    if (!s.njobs) add(o, n, "Jobless only");
    if (s.cross) add(o, n, "jobs from both sides");
    if (s.njobs != 4 && s.njobs) { snprintf(t, sizeof t, "%d job%s", (int)s.njobs, s.njobs == 1 ? "" : "s"); add(o, n, t); }
    if (!s.nodraw && get(&s, FO_SET)) add(o, n, set_text[get(&s, FO_SET)]);
    if (s.dup) add(o, n, "same job twice");
    if (s.shared) add(o, n, "one draw for both sides");
    if (s.late) add(o, n, "late jobs");
    if (s.reveal) add(o, n, "all jobs shown");
    if (s.freelancer) add(o, n, "Jobless always allowed");
    if (s.rule != FJ_RULE_ANY) add(o, n, rule_text[s.rule]);
    if (s.forbidden) add(o, n, "a forbidden job in the final part");
    if (s.last) add(o, n, s.last == FJ_LAST_CHOOSE ? "five chosen jobs in the final part" : "five random jobs in the final part");
    if (s.split) add(o, n, "jobs not shared in the final part");
}
void fo_save_text(const fj_settings_t *in, char *o, size_t n) {
    fj_settings_t s = *in;
    char t[48];
    fj_normal(&s);
    o[0] = 0;
    if (s.saves == 1) add(o, n, s.chapsave ? "no saves" : "saves only at the end of a chapter");
    if (s.saves > 1) { snprintf(t, sizeof t, "%d save%s for %s", (int)s.saves - 1, s.saves == 2 ? "" : "s", s.savesper ? "the whole run" : "each chapter"); add(o, n, t); }
    if (s.saves > 1 && s.chapsave) add(o, n, "chapter saves count too");
    if (s.quicksave == 1) add(o, n, "no Quick Save");
    if (s.quicksave > 1) { snprintf(t, sizeof t, "Quick Save loads %d time%s", (int)s.quicksave - 1, s.quicksave == 2 ? "" : "s"); add(o, n, t); }
    if (s.restore) add(o, n, "no save backups");
    if (s.gameover) add(o, n, "Game Over: back to the last map");
}
void fo_shuffle_text(const fj_settings_t *in, char *o, size_t n) {
    static const char *const what[] = {[FO_CHESTS] = "chests", [FO_COLLECT] = "fangs and Mog coins", [FO_BOXES] = "monster chests", [FO_SHOPS] = "weapon and armor shops", [FO_SPELLS] = "spell shops", [FO_PRICES] = "prices", [FO_ORDER] = "order of the jobs",
                                       [FO_ABILITIES] = "abilities", [FO_GROWTH] = "stats", [FO_GEAR] = "equipment", [FO_FOES] = "random encounters", [FO_EASYSTART] = "easier start off", [FO_BOSSES] = "bosses", [FO_DROPS] = "monster items", [FO_STEALS] = "items to steal"};
    fj_settings_t s = *in;
    fj_normal(&s);
    o[0] = 0;
    if (s.preset) { snprintf(o, n, "%s preset", k_opt[FO_PRESET].value[s.preset]); return; }
    for (int f = FO_CHESTS; f <= FO_STEALS; f++) {
        char t[48];
        if (!get(&s, f)) continue;
        snprintf(t, sizeof t, "%s%s", what[f], f == FO_BOSSES ? (get(&s, f) == 1 ? "" : get(&s, f) == 2 ? " (wide)" : " (wild)") : get(&s, f) != 2 ? "" : f == FO_BOXES ? " (any chest)" : " (wild)");
        add(o, n, t);
    }
}
int fo_no_healer(const fj_settings_t *s) {
    fj_draw_t d;
    if (!fj_has_draw(s) || fj_draw(s, &d)) return 0;
    for (int side = 0; side < 2; side++) {
        int ok = 0;
        for (int k = 0; k < d.n; k++) ok |= d.job[side][k] == 5 || d.job[side][k] == 8;
        if (!ok) return 1;
    }
    return 0;
}
