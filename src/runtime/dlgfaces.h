/* Faces in the field message window (owner's job for 0.9.3, layout A: "The face sits in the window and the text moves right"). Plain C, both
 * engines. Who speaks comes from the story file itself: an entry holds its text and its speaker's name in six languages, and the game keeps only
 * the language in use, so the English names are kept here when the file is loaded (before a language pack replaces anything): one list, the same
 * answer in every language. A name "<chaN>" is the party member N (member-NN.png, so a renamed hero keeps the face); any other name is looked up
 * in the pack's speakers.txt ("Name=file.png" lines); a name that is in neither ("???", a townsman) has no face. The pictures are the player's
 * art pack's (portraits.h); none are ours. */
#ifndef FFD_DLGFACES_H
#define FFD_DLGFACES_H
#include <stddef.h>
#include <stdint.h>
extern int g_dlg_faces;  /* host settings.c: settings.ini dialog_portraits (on / off) */
int dlgfaces_on(void);   /* the setting is on and there is a folder of pictures */
/* the story file as the game loads it (u16 BE count; per entry, for each language, `per` strings of u16 BE length, bytes, NUL): its English
 * speaker names replace the list kept before. limit: the bytes readable at t */
void dlgfaces_table(const uint8_t *t, size_t limit, int per, int nlang);
/* the picture of the speaker of story entry `entry` (or of the English name `name` when it is not NULL: a test): its file name in the pictures'
 * folder into out; 1 = there is one and it can be drawn (portraits_file(out, ..) gives the texture) */
int dlgfaces_file(int entry, const char *name, char *out, size_t n);
/* the layout, in the game's units: the window is 92 high; the picture is square, FACE_IN from the window's left and top; the text starts
 * FACE_TEXT from the window's left (16 without a face in the controller look, 42 in the touch look) */
enum { DLGFACE_SIZE = 86, DLGFACE_IN = 3, DLGFACE_TEXT = 102 };
#endif
