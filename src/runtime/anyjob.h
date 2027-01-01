/* Any job for either side: a hero may take the other side's jobs too (docs/decomp/ALLJOBS-SPEC-B162.md 3 on the decomp branch; idea: Jorsall1's port, MIT).
 * Shared by both engines (cui_eng.h); the hooks are in fourjob_hook.c / fourjob113.c. */
#pragma once
#include <stdint.h>

/* the game's side bits: 1 Light, 2 Dark */
enum { AJ_OFF, AJ_ONE, AJ_TWO };  /* AJ_ONE: a run's draw from both sides, one list; AJ_TWO: the cheat, or such a run without a draw: two lists with a switch */
int anyjob_mode(void);
void anyjob_set(int on);          /* the rule (gamerules.c) */
int anyjob_job_side(int job);     /* 1, 2, or 0 = a job of both sides */

/* CreateJobList: what the game's own code must see. 0 = leave it alone; 1 = learned bits b and *side are changed for this one call */
int anyjob_list(uint8_t b[3], const uint8_t *mem, uint8_t *side);
void anyjob_skills(void);         /* the skills the story gives by name to a job's own side */
int anyjob_switch(uint64_t menu); /* JobFunc's entry: 1 = the other list was asked for and shown, skip this tick's JobFunc */
int anyjob_menu_side(const uint8_t *mem);  /* CreateMemberMenuCommand: 1 = make it with both sides */

/* the host: the Job page's two names. -1 = not on the page, else the list shown (1 Light, 2 Dark) */
int anyjob_page(void);
void anyjob_ask(void);            /* the button / a tap: the other list, please */
const char *anyjob_word(int side);

/* Y on the Job page: the details of the job under the hand (the game's own view behind A and then Left / Right). 1 = Y opens them, 2 = they are up and Y opened them
 * (A does nothing there, so nobody changes the job by mistake), 0 = neither */
int jobinfo_page(void);
void jobinfo_ask(void);           /* with the game's confirm key in the same tick */
int jobinfo_wanted(void);         /* JobFunc's entry: run its body, then jobinfo_done */
void jobinfo_done(uint64_t menu);
const char *anyjob_points_word(void);  /* "Job points" */
void anyjob_frame(void);          /* once per logic tick, between renders (padui_frame) */
extern int anyjob_note_menu;     /* set with a note: it is for a page of the game's menu, at its top edge, and goes with the menu */
extern char anyjob_note[480];     /* a line for the player; the host shows it and clears it. "-" = take the last one away */
int rt_field_idle(void);          /* rewards.c / rewards113.c: on the field with nothing running */
