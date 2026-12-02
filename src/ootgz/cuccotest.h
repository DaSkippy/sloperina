/* Cucco drowning test (debug > tests > cucco tests > Try to Drown): Link, holding a cucco, taken to Kakariko's
 * well's ledge, sets it down and catches it so its drowning goes on in his hands (cuccotest.c). */
#ifndef CUCCOTEST_H
#define CUCCOTEST_H

#include <stdbool.h>

void cuccotest_toggle(void); /* start it (Link holding a cucco in child Kakariko), or stop it */
bool cuccotest_running(void);
extern bool cuccotest_move; /* take Link to the well's ledge first (on), or start where he stands (off) */
void cuccotest_frame(bool menu_open);

/* tests > cucco tests > void probe phase: the phase of Link's ground probe C (0-9: which of its 64 rays it fires a
 * frame) a held drowning cucco's teleport starts from, as the frame of the pull sees it; set while the cucco jumps,
 * fades out or is hidden. CUCCOTEST_PHASE_OFF: left alone; CUCCOTEST_PHASE_CYCLE: 0 to 9, the next each teleport */
#define CUCCOTEST_PHASE_OFF   -1
#define CUCCOTEST_PHASE_CYCLE 10
int cuccotest_phase_get(void);
void cuccotest_phase_set(int phase);

#endif
