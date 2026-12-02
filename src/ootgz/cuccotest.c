/* Cucco drowning test (debug > tests > cucco tests > Try to Drown): the cucco's drowning stored in Link's hands at
 * the edge of water, by itself.
 *
 * Start it with Link holding a cucco in child Kakariko. It:
 *   0. moves him to the well's ledge (LEDGE), facing the water, the cucco along: a step at a time over the ground (a
 *      held cucco's body stays where it was when only Link is moved, and pulls him back), then put on the spot until
 *      he stays there (unless cuccotest_move is off: then from where he stands, facing the water himself);
 *   1. presses A: he sets the cucco down into the water;
 *   2. presses A again the first frame it's fallen below GRAB_Y (in every stored drowning logged at the well, the pick
 *      up began as it fell past 99.64 to 99.74, about 8 frames before it counts as in the water);
 *   3. watches: stored if it goes on drowning in his hands. Caught but not drowning: from 1 again, up to TRIES times.
 * Then it stops, the result in the log ("cucco test: ...") and on screen. It moves nothing else. Choosing it again stops
 * it; it waits while the menu is open. Its A presses go through the remote's input (input.h): don't run a remote
 * script's input meanwhile. */
#include "cuccotest.h"

#include <stdio.h>
#include <string.h>

#include "drownview.h"
#include "enemyhp.h" /* actors_near */
#include "gfx.h"
#include "input.h"
#include "levitate.h" /* link_record_status */
#include "link.h"
#include "position.h"
#include "sys.h"

float atan2f(float y, float x); /* from sdk */

static const float LEDGE[3] = { -25.320f, 100.107f, 46.580f }; /* on the well's ledge, the water in front */
#define LEDGE_FACING 185.5f
#define STEP 0.3f          /* metres Link is moved at a time with the cucco */
#define STEP_FRAMES 3      /* frames between */
#define RISE 2.0f          /* moved this far above both ends on the way, clear of the ground */

#define GRAB_Y 99.72f   /* A again once the set down cucco has fallen below this (the well's water) */
#define MISSED_Y 99.30f /* ... or it's too late */
#define PRESS_FRAMES 2
#define TRIES 3         /* caught but not drowning: set down again this many times */

enum { CT_OFF, CT_MOVE, CT_SETTLE, CT_START, CT_SETDOWN, CT_FALL, CT_GRAB };
bool cuccotest_move = true; /* take him to the ledge first (menu: move Link to the ledge) */
static int state;
static uintptr_t cucco;
static int frames, tries, presses, drowning_n, press_left;
static float grab_y;
/* the move: through up to three points, a step every STEP_FRAMES frames, then put on the last until he stays there */
static float way[3][3], cur[3];
static int way_n, way_i, lost;

/* two strings the same (the C library's compare isn't among the imports, lib/imports.txt) */
static bool eq(const char *a, const char *b)
{
  for (; *a && *a == *b; a++, b++)
    ;
  return *a == *b;
}

static float root(float v)
{
  float r;
  __asm__("fsqrt %s0, %s1" : "=w"(r) : "w"(v > 0 ? v : 0));
  return r;
}

static float link_facing_deg(void)
{
  double fx, fz;
  if (!link_facing(&fx, &fz))
    return -1;
  float d = atan2f((float)fx, (float)fz) * (180.0f / 3.14159265f);
  return d < 0 ? d + 360.0f : d;
}

static bool link_at(float out[3])
{
  vec3f_t p;
  if (!link_drawn_pos(&p))
    return false;
  out[0] = p.x, out[1] = p.y, out[2] = p.z;
  return true;
}

static bool cucco_at(float out[3])
{
  if (!cucco || !sys_mapped(cucco + 0x31C, 12, SYS_PERM_R))
    return false;
  memcpy(out, (const void *)(cucco + 0x31C), 12);
  return out[0] == out[0];
}

/* the cucco straight above him, where he carries it */
static bool held(void)
{
  float l[3], c[3];
  if (!link_at(l) || !cucco_at(c))
    return false;
  float dx = c[0] - l[0], dz = c[2] - l[2], dy = c[1] - l[1];
  return dx * dx + dz * dz < 0.09f && dy > 0.7f && dy < 1.1f;
}

/* its drowning's state in words (drownview.h DW_STATE: "idle", "in the water", "looking for land", "jump 2 of 3"...) */
static const char *drown_state(void)
{
  static char buf[48];
  if (drownview_watched() != cucco)
    drownview_watch(cucco);
  buf[0] = 0;
  drownview_text(DW_STATE, buf, sizeof(buf));
  return buf;
}

static bool drowning(const char *s)
{
  return s[0] && !eq(s, "idle") && !eq(s, "-") && !eq(s, "respawned") && !eq(s, "jumped out");
}

static void press_a(void)
{
  input_remote_active = true;
  input_remote_buttons = BTN_A;
  press_left = PRESS_FRAMES;
}

static void go(int s)
{
  state = s;
  frames = 0;
}

static void stop(const char *why)
{
  if (press_left) {
    input_remote_active = false;
    input_remote_buttons = 0;
    press_left = 0;
  }
  state = CT_OFF;
  log_printf("cucco test: %s", why);
  gfx_logf("cucco test: %s", why);
}

bool cuccotest_running(void)
{
  return state != CT_OFF;
}

/* the held cucco near Link, or 0 */
static uintptr_t find_held(void)
{
  static actor_near_t near[24];
  int n = actors_near(3.0f, near, 24);
  for (int i = 0; i < n; i++)
    if (near[i].name && eq(near[i].name, "Animal_Cucco")) {
      cucco = near[i].actor;
      if (held())
        return cucco;
    }
  cucco = 0;
  return 0;
}

void cuccotest_toggle(void)
{
  if (state != CT_OFF) {
    stop("stopped");
    return;
  }
  if (!find_held()) {
    gfx_logf("cucco test: pick up a cucco first (at the edge, facing the water)");
    return;
  }
  tries = 0;
  float l[3];
  if (!link_at(l)) {
    gfx_logf("cucco test: Link not found");
    return;
  }
  /* to the ledge: up, across, down (or straight there when he's already close) */
  float top = (l[1] > LEDGE[1] ? l[1] : LEDGE[1]) + RISE;
  float dx = LEDGE[0] - l[0], dz = LEDGE[2] - l[2];
  if (!cuccotest_move) { /* where he stands */
    go(CT_START);
    gfx_logf("cucco test: close the menu (choose it again to stop)");
    return;
  }
  memcpy(cur, l, sizeof(cur));
  way_n = 0;
  if (dx * dx + dz * dz > 0.25f) {
    way[0][0] = l[0], way[0][1] = top, way[0][2] = l[2];
    way[1][0] = LEDGE[0], way[1][1] = top, way[1][2] = LEDGE[2];
    way_n = 2;
  }
  memcpy(way[way_n++], LEDGE, sizeof(way[0]));
  way_i = 0;
  lost = 0;
  go(CT_MOVE);
  gfx_logf("cucco test: close the menu (choose it again to stop)");
}

/* --- void probe phase (tests > cucco tests > void probe phase) -----------------------------------------------
 * Link's ground probe (probe = [[Link+0x270]+0x460], both builds; FINDINGS 9.8, 9.25) keeps the nearest grid ground
 * it has found (probe C) and fires 6 or 7 of its 64 rays a frame, which ones by a phase counting 0..9 at probe+0x1160.
 * After a held drowning cucco's teleport the probe straight down misses, so whether Link voids depends on what the
 * pull's next frame's rays find: from the well route's start, the pull's own frame at phase 1 or 9 voids (logged by
 * cucco_tools/cucco_log.py --phase-test). This sets the phase every frame while the held cucco jumps, fades out or
 * is hidden, so the pull (Link moved over PHASE_PULL in a frame) starts from the chosen one, then leaves it to count
 * on. It's written one behind: the game counts it on once more before the pull's frame. */
#define PHASE_PULL 4.0f
#define PROBE_PHASE 0x1160
static int phase_setting = CUCCOTEST_PHASE_OFF;
static int phase_next;        /* cycle: the next teleport's */
static int phase_now = -1;    /* this teleport's, while it's set */
static bool phase_done;       /* this drowning's teleport has had its phase */
static uintptr_t phase_cucco; /* the held cucco it watches */
static float phase_last[3];
static bool phase_had_last;
static int phase_search;      /* frames until it looks for a held cucco again */

int cuccotest_phase_get(void) { return phase_setting; }

void cuccotest_phase_set(int phase)
{
  phase_setting = phase;
  phase_next = 0;
  phase_now = -1;
  phase_done = false;
  if (phase == CUCCOTEST_PHASE_OFF || phase == CUCCOTEST_PHASE_CYCLE)
    log_printf("cucco test: void probe phase %s", phase == CUCCOTEST_PHASE_OFF ? "off" : "cycle");
  else
    log_printf("cucco test: void probe phase %d", phase);
}

static bool actor_pos(uintptr_t actor, float out[3])
{
  if (!actor || !sys_mapped(actor + 0x31C, 12, SYS_PERM_R))
    return false;
  memcpy(out, (const void *)(actor + 0x31C), 12);
  return out[0] == out[0];
}

/* that cucco straight above Link, where he carries it */
static bool held_actor(uintptr_t actor, const float l[3])
{
  float c[3];
  if (!actor_pos(actor, c))
    return false;
  float dx = c[0] - l[0], dz = c[2] - l[2], dy = c[1] - l[1];
  return dx * dx + dz * dz < 0.09f && dy > 0.7f && dy < 1.1f;
}

static uintptr_t probe_phase_addr(void)
{
  uintptr_t link = link_actor(), comps = 0, probe = 0;
  if (link && sys_mapped(link + 0x270, 8, SYS_PERM_R))
    comps = sys_ptr(link + 0x270);
  if (comps && !(comps & 7) && sys_mapped(comps + 0x460, 8, SYS_PERM_R))
    probe = sys_ptr(comps + 0x460);
  return probe && !(probe & 7) && sys_mapped(probe + PROBE_PHASE, 4, SYS_PERM_R | SYS_PERM_W) ? probe + PROBE_PHASE : 0;
}

static void phase_frame(void)
{
  float l[3];
  if (phase_setting == CUCCOTEST_PHASE_OFF || !link_at(l))
    return;
  float dx = l[0] - phase_last[0], dy = l[1] - phase_last[1], dz = l[2] - phase_last[2];
  bool pulled = phase_had_last && dx * dx + dy * dy + dz * dz > PHASE_PULL * PHASE_PULL;
  memcpy(phase_last, l, sizeof(phase_last));
  phase_had_last = true;
  if (phase_now >= 0 && pulled) { /* the teleport's pull: left to count on from here */
    log_printf("cucco test: teleport with void probe phase %d", phase_now);
    gfx_logf("cucco test: teleport with void probe phase %d", phase_now);
    phase_now = -1;
    phase_done = true;
    return;
  }
  if (!held_actor(phase_cucco, l)) { /* a held cucco: looked for a few times a second */
    phase_cucco = 0;
    if (phase_search-- > 0)
      return;
    phase_search = 10;
    static actor_near_t near[24];
    int n = actors_near(3.0f, near, 24);
    for (int i = 0; i < n && !phase_cucco; i++)
      if (near[i].name && eq(near[i].name, "Animal_Cucco") && held_actor(near[i].actor, l))
        phase_cucco = near[i].actor;
    if (!phase_cucco) {
      phase_now = -1;
      phase_done = false;
      return;
    }
  }
  char s[48] = "";
  if (drownview_watched() != phase_cucco)
    drownview_watch(phase_cucco); /* (its drowning state, as the drown watches show it) */
  drownview_text(DW_STATE, s, sizeof(s));
  bool before = (s[0] == 'j' && s[1] == 'u' && s[2] == 'm' && s[3] == 'p') || eq(s, "fading out") || eq(s, "hidden");
  if (!before) {
    phase_now = -1;
    phase_done = false; /* the next drowning's teleport */
    return;
  }
  if (phase_done)
    return;
  if (phase_now < 0) {
    phase_now = phase_setting == CUCCOTEST_PHASE_CYCLE ? phase_next : phase_setting;
    if (phase_setting == CUCCOTEST_PHASE_CYCLE)
      phase_next = (phase_next + 1) % 10;
    log_printf("cucco test: void probe phase %d for this teleport (the cucco %s)", phase_now, s);
    gfx_logf("cucco test: void probe phase %d for this teleport", phase_now);
  }
  uintptr_t at = probe_phase_addr();
  if (at)
    *(volatile uint32_t *)at = (uint32_t)((phase_now + 9) % 10);
}

void cuccotest_frame(bool menu_open)
{
  phase_frame();
  if (state == CT_OFF)
    return;
  if (press_left && --press_left == 0) {
    input_remote_active = false;
    input_remote_buttons = 0;
  }
  if (menu_open)
    return;
  if (drownview_kind(cucco) != DV_CUCCO) {
    stop("the cucco is gone");
    return;
  }
  float l[3];
  if (link_record_status() != REC_READY || !link_at(l))
    return;
  frames++;
  switch (state) {
    case CT_MOVE: { /* a step every STEP_FRAMES frames */
      lost = held() ? 0 : lost + 1;
      if (lost > 45) {
        stop("the cucco left his hands on the way to the ledge");
        return;
      }
      if ((frames - 1) % STEP_FRAMES)
        break;
      const float *to = way[way_i];
      float x = to[0] - cur[0], y = to[1] - cur[1], z = to[2] - cur[2];
      float d = root(x * x + y * y + z * z);
      if (d <= STEP) {
        memcpy(cur, to, sizeof(cur));
        way_i++;
      } else
        for (int k = 0; k < 3; k++)
          cur[k] += (to[k] - cur[k]) * (STEP / d);
      position_set(cur[0], cur[1], cur[2], LEDGE_FACING);
      position_load();
      if (way_i >= way_n) {
        tries = 0;
        go(CT_SETTLE);
      }
      break;
    }

    case CT_SETTLE: { /* put on the ledge until he stays within 1 cm, facing the water, the cucco in his hands */
      if (frames % STEP_FRAMES)
        break;
      float dx = l[0] - LEDGE[0], dz = l[2] - LEDGE[2];
      float turn = link_facing_deg() - LEDGE_FACING;
      turn = turn > 180 ? turn - 360 : turn < -180 ? turn + 360 : turn;
      if (dx * dx + dz * dz < 0.0001f && turn < 0.5f && turn > -0.5f && held()) {
        tries = 0;
        go(CT_START);
        break;
      }
      if (++tries > 20) {
        stop(held() ? "Link wouldn't stay on the ledge" : "the cucco left his hands on the ledge");
        return;
      }
      position_set(LEDGE[0], LEDGE[1], LEDGE[2], LEDGE_FACING);
      position_load();
      break;
    }

    case CT_START:
      presses = 0;
      press_a();
      go(CT_SETDOWN);
      break;

    case CT_SETDOWN: /* until it's out of his hands */
      if (!held() && frames > 3) {
        go(CT_FALL);
      } else if (frames > 40) {
        if (++presses > 2) {
          stop("Link won't set the cucco down");
          return;
        }
        press_a();
        frames = 0;
      }
      break;

    case CT_FALL: { /* A again as it falls past GRAB_Y */
      float c[3];
      if (!cucco_at(c))
        break;
      if (c[1] < MISSED_Y || frames > 120) {
        char why[96];
        snprintf(why, sizeof(why), "missed (the cucco at y %.2f after %d frames: %s)", (double)c[1], frames,
                 drown_state());
        stop(why);
        return;
      }
      if (c[1] < GRAB_Y) {
        grab_y = c[1];
        press_a();
        drowning_n = 0;
        go(CT_GRAB);
      }
      break;
    }

    case CT_GRAB: { /* stored: drowning on in his hands */
      const char *s = drown_state();
      drowning_n = held() && drowning(s) ? drowning_n + 1 : 0;
      if (drowning_n >= 4) {
        char why[96];
        snprintf(why, sizeof(why), "stored (%s in his hands; A at y %.2f)", s, (double)grab_y);
        stop(why);
        return;
      }
      if (frames > 90) {
        char why[96];
        if (!held()) {
          snprintf(why, sizeof(why), "not caught (A at y %.2f; the cucco: %s)", (double)grab_y, s);
          stop(why);
          return;
        }
        if (++tries >= TRIES) {
          snprintf(why, sizeof(why), "caught but not drowning, %d times (A at y %.2f)", tries, (double)grab_y);
          stop(why);
          return;
        }
        log_printf("cucco test: caught but not drowning (A at y %.2f; %s): again", (double)grab_y, s);
        go(CT_START);
      }
      break;
    }

    default:
      break;
  }
}
