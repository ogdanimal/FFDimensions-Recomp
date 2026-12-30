/* The update's version numbers: ours, and which one is newer. Three or four numbers as in our tags (0.9.6, 0.9.6.1); a tag with anything else in it (a
 * suffix such as -beta, a leading 0, a sign, a space) is no version and is never offered */
#pragma once
enum { UPDATE_VER = 24 };
int update_ver_ok(const char *v);                               /* "0.9.6" or "0.9.6.1" */
int update_ver_newer(const char *a, const char *b);             /* 1 = both are versions and a is higher than b. 0.9.6 and 0.9.6.0 are the same */
int update_ver_of_tag(const char *tag, char out[UPDATE_VER]);   /* "v0.9.6" -> "0.9.6"; 0 = not a tag of ours */
const char *update_ver_own(void);                               /* this program's number, on every system */
int update_ver_release(void);                                   /* 1 = built from the tag of that number (CMakeLists.txt); 0 = an own build: never looks */
