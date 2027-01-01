/* The picture of a run of Dimensional Rifts ("Your run"): 1200 x 675, for a chat or a post. Only drawing: what it says is runresult.c's. The look is in one
 * place, runpic.c. The figures are the player's own game's, so a picture is made on their computer and never comes with the program. */
#pragma once
#include "overlay.h"
#include "runcount.h"

#define RUNPIC_W 1200
#define RUNPIC_H 675
#define RUNPIC_TILES 5
#define RUNPIC_CELL 512        /* a figure sheet: 512 x 512, cells of 50 x 50 */
typedef struct {
    char mode[48];                                                     /* "Dimensional Job Fiesta" */
    char state[32];                                                    /* "Chapter 2"; done: "Finished!", in a green box */
    int done;
    int n; struct { int hero, job, level; char name[40]; } who[RC_HEROES];   /* name: the job's. No hero names: a player may have typed a real one */
    int nt; struct { char value[24], label[24]; } tile[RUNPIC_TILES];
    char rules[1024];                                                  /* what is not standard, in short: items with ", " between them */
    char code[80] /* FJ_CODE_SIZE */, check[8], made[48];                                 /* made: the program and its version */
} runpic_t;
/* a sheet as RUNPIC_CELL x RUNPIC_CELL x 4 bytes (malloc), NULL = none: that hero's place stays without a figure */
typedef uint8_t *(*runpic_sheet_fn)(int sheet, int hero);
int runpic_sheet(int job);                                             /* the sheet of a job id */
void runpic_draw(ov_canvas *c, const runpic_t *p, runpic_sheet_fn sheet);   /* c gets the picture's size */
