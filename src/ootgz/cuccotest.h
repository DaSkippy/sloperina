/* Cucco drowning test (debug > tests > cucco tests > Try to Drown): Link, holding a cucco, taken to Kakariko's
 * well's ledge, sets it down and catches it so its drowning goes on in his hands (cuccotest.c). */
#ifndef CUCCOTEST_H
#define CUCCOTEST_H

#include <stdbool.h>

void cuccotest_toggle(void); /* start it (Link holding a cucco in child Kakariko), or stop it */
bool cuccotest_running(void);
extern bool cuccotest_move; /* take Link to the well's ledge first (on), or start where he stands (off) */
void cuccotest_frame(bool menu_open);

#endif
