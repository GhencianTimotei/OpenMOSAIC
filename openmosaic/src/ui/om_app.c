/*
 * Screens: chain -> settings of a module / action menu -> module picker, system.
 *   MASTER (left):    turn = master volume, on every page
 *                     push = back; on the chain: selected module on/off
 *                     hold = presets
 *   SELECTOR (right): turn = select, or change the value being edited
 *                     push = open / edit / confirm,  hold = menu of the page
 *   A, B, C: presets of the bank, or (STOMP) the modules assigned to them
 *   A+B (down arrow): bank down, held = STOMP on/off
 *   B+C (up arrow):   bank up,   held = TUNER
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "om_app.h"
#include "om_engine.h"
#include "om_gfx.h"
#include "om_preset.h"
#include "om_tuner.h"
#include "om_midi.h"

#define BG     RGB(24, 24, 24)
#define PANEL  RGB(56, 52, 48)
#define TRACK  RGB(64, 60, 56)
#define FG     RGB(248, 240, 232)
#define DIM    RGB(176, 168, 160)
#define GREEN  RGB(88, 212, 120)
#define AMBER  RGB(255, 180, 40)
#define RED    RGB(255, 72, 56)
#define ACCENT RGB(70, 160, 255)            /* LEDs of presets */

static const om_sys_t *g_sys;
static uint16_t cat_color(const char *c)
{
    static const struct { const char *n; uint16_t c; } T[] = {
        { "Drive", RGB(230, 120, 30) }, { "Amp", RGB(205, 60, 60) }, { "Dynamics", RGB(60, 160, 80) },
        { "Modulation", RGB(150, 90, 220) }, { "Time", RGB(50, 120, 220) }, { "Tone", RGB(30, 155, 160) }, { "Synth", RGB(215, 60, 160) } };
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) if (!strcmp(T[i].n, c)) return T[i].c;
    return RGB(110, 110, 125);
}

/* ---- state -------------------------------------------------------------- */
typedef enum { CHAIN, PARAMS, MENU, PICKER, SYSTEM, DFU_ASK, PRESETS, NAMING, ERASE_ASK, SLOT_MENU, BANK, TUNER } page_t;
static page_t s_page;
static int s_sel, s_par, s_item, s_pick, s_replace, s_sys, s_moving, s_slot, s_cur, s_ed, s_act, s_bank = -1;
static float s_old;                         /* value before editing */
static char s_edit[OM_NAME_LEN + 1];
static volatile int s_dirty = 1;
static uint32_t s_turn_ms, s_tap[2], s_note_until, s_now;
static char s_note[40];
static int s_fdown, s_fwait = -1, s_fpair, s_fdone, s_fswallow;     /* footswitches */
static uint32_t s_fms;
static float s_cents; static int s_tnote = -1;      /* tuner reading */

enum { M_ADD_BEFORE, M_ADD_AFTER, M_MOVE, M_REPLACE, M_COPY, M_FOOT, M_RESET, M_REMOVE, M_SAVE, M_PRESETS, M_SYSTEM, M_N };
static const char *const s_menu[M_N] = { "Add before", "Add after", "Move", "Replace", "Duplicate", "Footswitch", "Reset settings", "Remove", "Save preset", "Presets", "System" };
static const char *const s_slot_menu[2] = { "Save here", "Delete" };
enum { S_INPUT, S_USB, S_BT, S_BTVOL, S_TEMPO, S_FOOT, S_VIEW, S_DFU, S_N };

void om_app_touch(void) { s_dirty = 1; }
static void note(const char *t) { snprintf(s_note, sizeof s_note, "%s", t); s_note_until = s_now + 1500; s_dirty = 1; }
void om_app_note(const char *t) { note(t); s_note_until += 4000; }
/* for the serial shell and tests */
const char *om_app_state(void)
{
    static char t[128];
    snprintf(t, sizeof t, "page %d module %d bank %d A-B-C %s volume %d switches %x wait %d pair %d done %d note '%s'",
             (int)s_page, s_sel, s_bank, om_foot_mode ? "presets" : "stomp", om_volume, s_fdown, s_fwait, s_fpair, s_fdone, s_note);
    return t;
}
static int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

static int insert(int pos, const om_module_t *m)
{
    int e = om_engine_insert(m, pos);
    if (e) note(e == -1 ? "Chain is full (16)" : "Not enough memory");
    else s_sel = pos;
    return e;
}
static int duplicate(int pos)
{
    const om_node_t *n = om_engine_node(pos);
    if (!n) return -9;
    int e = insert(pos + 1, n->mod);
    if (e) return e;
    for (uint32_t i = 0; i < n->mod->n_params; i++) om_engine_set(pos + 1, i, om_engine_get(pos, i));
    om_engine_enable(pos + 1, n->enabled);
    om_engine_foot(pos + 1, n->foot);
    return 0;
}
/* presets are numbered as on the case: bank and switch, 1A 1B 1C 2A ... */
#define BANKS (OM_PRESETS / 3)
static const char *slot_id(int i) { static char t[8]; snprintf(t, sizeof t, "%d%c", i / 3 + 1, 'A' + i % 3); return t; }
static int bank(void) { return s_bank >= 0 ? s_bank : om_preset_current() >= 0 ? om_preset_current() / 3 : 0; }
static void open_presets(void) { s_page = PRESETS; if (om_preset_current() >= 0) s_slot = om_preset_current(); }
static int load_preset(int i)
{
    char t[40];
    int r = om_preset_load(i);
    if (r < 0) { note("Could not load it"); return r; }
    s_sel = 0; s_bank = i / 3;
    if (r) snprintf(t, sizeof t, "%d module%s missing", r, r > 1 ? "s" : "");
    else snprintf(t, sizeof t, "%s  %s", slot_id(i), om_preset_name(i));
    note(t);
    return r;
}
static void foot_preset_at(int i)
{
    char t[24];
    if (!om_preset_name(i)) { snprintf(t, sizeof t, "%s is empty", slot_id(i)); note(t); return; }
    load_preset(i); s_slot = i; s_page = CHAIN;
}
static void foot_preset(int k) { foot_preset_at(bank() * 3 + k); }
static const char LETTERS[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-+&./#!";
static void open_naming(void)
{
    const char *n = om_preset_name(s_slot);
    char t[24];
    if (!n && om_preset_current() < 0) { snprintf(t, sizeof t, "Preset %s", slot_id(s_slot)); n = t; }
    if (!n) n = om_preset_name(om_preset_current());
    memset(s_edit, ' ', OM_NAME_LEN); s_edit[OM_NAME_LEN] = 0;
    memcpy(s_edit, n, strlen(n));
    s_cur = 0; s_page = NAMING;
}
static void save_named(void)
{
    char n[OM_NAME_LEN + 1], t[40];
    int l = OM_NAME_LEN;
    memcpy(n, s_edit, sizeof n);
    while (l && n[l - 1] == ' ') n[--l] = 0;
    if (om_preset_save(s_slot, n)) { note("Not saved"); return; }
    snprintf(t, sizeof t, "Saved: %s", om_preset_name(s_slot)); note(t);
    s_bank = s_slot / 3; s_page = CHAIN;
}
static void save_menu(void)                 /* the loaded place, else the first empty one */
{
    s_slot = om_preset_current();
    for (int i = 0; s_slot < 0 && i < OM_PRESETS; i++) if (!om_preset_name(i)) s_slot = i;
    if (s_slot < 0) s_slot = 0;
    open_naming();
}
static void volume(int d)
{
    char t[24];
    om_volume = (uint8_t)clampi(om_volume + 2 * d, 0, 100);
    snprintf(t, sizeof t, om_volume ? "Volume %d%%" : "Muted", om_volume); note(t);
}
static void menu_do(void)
{
    const om_node_t *n = om_engine_node(s_sel);
    if (s_item == M_FOOT) { if (n) om_engine_foot(s_sel, (n->foot + 1) & 3); return; }     /* stays open */
    s_page = CHAIN; s_replace = 0;
    switch (s_item) {
    case M_ADD_BEFORE: s_page = PICKER; break;
    case M_ADD_AFTER:  if (n) s_sel++; s_page = PICKER; break;
    case M_MOVE:       if (n) s_moving = 1; break;
    case M_PRESETS:    open_presets(); break;
    case M_SAVE:       save_menu(); break;
    case M_REPLACE:    if (n) { s_replace = 1; s_page = PICKER; } break;
    case M_COPY:       duplicate(s_sel); break;
    case M_RESET:      if (n) { for (uint32_t i = 0; i < n->mod->n_params; i++) om_engine_set(s_sel, i, n->mod->params[i].def); note("Settings reset"); } break;
    case M_REMOVE:     if (n) { om_engine_remove(s_sel); if (s_sel && s_sel >= om_engine_count()) s_sel--; } break;
    case M_SYSTEM:     s_page = SYSTEM; s_sys = 0; break;
    }
}
static void pick_do(void)
{
    const om_module_t *m = om_module_at(s_pick);
    int count = om_engine_count();
    s_page = CHAIN;
    if (s_replace) {            /* out first: frees its memory and its place */
        om_engine_remove(s_sel);
        insert(s_sel, m);
    } else insert(clampi(s_sel, 0, count), m);
}
static void sys_change(int d)
{
    if (s_sys == S_INPUT) om_in_mode = (uint8_t)clampi(om_in_mode + d, 0, OM_IN_OFF);
    else if (s_sys == S_USB) om_usb_mode = (uint8_t)clampi(om_usb_mode + d, 0, OM_USB_FX);
    else if (s_sys == S_BT) om_bt_mode = (uint8_t)clampi(om_bt_mode + d, 0, OM_BT_FX);
    else if (s_sys == S_BTVOL) om_bt_volume = (uint8_t)clampi(om_bt_volume + 2 * d, 0, 100);
    else if (s_sys == S_FOOT) om_foot_mode = (uint8_t)clampi(om_foot_mode + d, 0, 1);
    else if (s_sys == S_VIEW) om_view = (uint8_t)clampi(om_view + d, 0, 1);
    else if (s_sys == S_TEMPO) om_engine_set_tempo(floorf(om_engine_tempo() + 0.5f) + d);
}
static void tap(uint32_t at)
{
    uint32_t a = at - s_tap[0], b = s_tap[0] - s_tap[1];
    char t[24];
    if (a > 200 && a < 2000) {
        if (b > a * 3 / 4 && b < a * 5 / 4) a = (a + b) / 2;
        om_engine_set_tempo(60000.0f / (float)a);
        snprintf(t, sizeof t, "Tempo %d BPM", (int)(om_engine_tempo() + 0.5f)); note(t);
    } else note("Tap again");
    s_tap[1] = s_tap[0]; s_tap[0] = at;
}
static void toggle(void)
{
    const om_node_t *n = om_engine_node(s_sel);
    char t[40];
    if (!n) return;
    int on = !(n->enabled && !n->overload);
    om_engine_enable(s_sel, on);
    snprintf(t, sizeof t, "%s %s", n->mod->name, on ? "on" : "off"); note(t);
}

/* ---- footswitches --------------------------------------------------------- */
#define PAIR_MS 100             /* the second switch of a pair may come this late */
#define HOLD_MS 600

/* STOMP: everything assigned to the switch; without an assignment A = all
 * effects off, B = tap tempo, C = the selected module. */
static void stomp(int k, uint32_t at)
{
    int any = 0, on = 0, count = om_engine_count();
    const om_node_t *last = 0;
    char t[40];
    for (int i = 0; i < count; i++) {
        const om_node_t *n = om_engine_node(i);
        if (n->foot != k + 1) continue;
        any++; last = n; on |= n->enabled && !n->overload;
    }
    if (any) {
        for (int i = 0; i < count; i++) if (om_engine_node(i)->foot == k + 1) om_engine_enable(i, !on);
        if (any > 1) snprintf(t, sizeof t, "%c: %d modules %s", 'A' + k, any, on ? "off" : "on");
        else snprintf(t, sizeof t, "%s %s", last->mod->name, on ? "off" : "on");
        note(t);
    }
    else if (k == 0) { om_engine_bypass(!om_engine_bypassed()); note(om_engine_bypassed() ? "All effects off" : "Effects on"); }
    else if (k == 1) tap(at);
    else toggle();
}
static void foot_single(int k)
{
    s_moving = 0; s_dirty = 1; s_note[0] = 0;
    if (s_page == BANK || om_foot_mode) foot_preset(k); else stomp(k, s_fms);
}
static void foot_pair(int up, int held)
{
    s_moving = 0; s_dirty = 1; s_note[0] = 0;
    if (!held) {
        s_bank = (bank() + (up ? 1 : BANKS - 1)) % BANKS;
        s_page = BANK;
    } else if (up) s_page = TUNER;
    else {
        om_foot_mode = !om_foot_mode;
        s_page = CHAIN; note(om_foot_mode ? "A B C: presets" : "A B C: STOMP");
    }
}
static void settle(void)
{
    if (s_page != PARAMS && s_page != SYSTEM) s_ed = 0;
    if (s_page != CHAIN) s_moving = 0;
    om_tuner_on = s_page == TUNER;
    int count = om_engine_count();
    if (s_page != PICKER) s_sel = clampi(s_sel, 0, count < OM_NODES_MAX ? count : count - 1);
}
static void foot(const om_input_ev_t *ev, uint32_t now)
{
    int k = ev->key - OM_FS_A;
    if (ev->type == OM_EV_DOWN) {
        s_fdown |= 1 << k;
        if (s_page == TUNER) { s_page = CHAIN; s_fswallow = 1; }        /* any switch leaves the tuner */
        if (s_fswallow || s_fpair) return;
        if (s_fwait >= 0 && now - s_fms < PAIR_MS && (s_fwait == 1 || k == 1) && s_fwait != k) {
            s_fpair = s_fwait + k == 1 ? 1 : 2; s_fwait = -1; s_fdone = 0; s_fms = now;
            return;
        }
        if (s_fwait >= 0) foot_single(s_fwait);
        s_fwait = k; s_fms = now;
    } else if (ev->type == OM_EV_UP) {
        s_fdown &= ~(1 << k);
        if (s_fwait == k) { s_fwait = -1; foot_single(k); }
        if (s_fpair && !s_fdone) { s_fdone = 1; foot_pair(s_fpair == 2, 0); }
        if (!s_fdown) s_fpair = s_fswallow = 0;
    }
}
static unsigned s_sel_uid;                  /* the selected module, 0 = none */
static unsigned sel_uid(void) { const om_node_t *n = om_engine_node(s_sel); return n ? n->uid : 0; }
void om_app_tick(uint32_t now)
{
    s_sel_uid = sel_uid();
    if (s_fwait >= 0 && now - s_fms >= PAIR_MS) { int k = s_fwait; s_now = now; s_fwait = -1; foot_single(k); settle(); }
    if (s_fpair && !s_fdone && now - s_fms >= HOLD_MS) { s_now = now; s_fdone = 1; foot_pair(s_fpair == 2, 1); settle(); }
}

/* ---- MIDI ----------------------------------------------------------------- */
static void midi_preset(int i)
{
    if (i >= 0 && i < OM_PRESETS) { s_moving = 0; foot_preset_at(i); }
}
void om_app_midi(uint8_t st, uint8_t cc, uint8_t v, uint32_t at)
{
    int on = v >= 64, count = om_engine_count(), i;
    s_now = at; s_dirty = 1;
    om_state_by_midi();
    if ((st & 0xF0) == 0xC0) midi_preset(cc);
    else if ((st & 0xF0) != 0xB0) return;
    else if (cc == OM_CC_VOLUME) om_volume = (uint8_t)((v * 100 + 63) / 127);
    else if (cc >= OM_CC_MODULE && cc < OM_CC_MODULE + OM_NODES_MAX) { if (cc - OM_CC_MODULE < count) om_engine_enable(cc - OM_CC_MODULE, on); }
    else if (cc == OM_CC_EFFECTS) om_engine_bypass(!on);
    else if (cc >= OM_CC_KNOB && cc < OM_CC_KNOB + OM_CC_KNOBS) {
        const om_node_t *n = om_engine_node(st & 15);
        i = cc - OM_CC_KNOB;
        if (n && i < (int)n->mod->n_params) om_engine_set(st & 15, (uint32_t)i, om_param_from_norm(&n->mod->params[i], (float)v / 127.0f));
    }
    else if (cc == OM_CC_TUNER) { if (on) s_page = TUNER; else if (s_page == TUNER) s_page = CHAIN; }
    else if (!on) return;                       /* the rest are buttons */
    else if (cc == OM_CC_PRESET_DOWN || cc == OM_CC_PRESET_UP) midi_preset(om_preset_step(cc == OM_CC_PRESET_UP ? 1 : -1));
    else if (cc == OM_CC_BANK_DOWN || cc == OM_CC_BANK_UP) {
        i = om_preset_current() < 0 ? 0 : om_preset_current();
        midi_preset((i + (cc == OM_CC_BANK_UP ? 3 : OM_PRESETS - 3)) % OM_PRESETS);
    }
    else if (cc >= OM_CC_FOOT_A && cc <= OM_CC_FOOT_C) {
        i = cc - OM_CC_FOOT_A;
        s_moving = 0;
        if (s_page == TUNER) s_page = CHAIN;    /* as with the real switches */
        else if (s_page == BANK || om_foot_mode) foot_preset(i); else stomp(i, at);
    }
    else if (cc == OM_CC_TAP) tap(at);
    settle();
}

/* ---- app ------------------------------------------------------------------ */
int  om_app_load(int i)
{
    if (i < 0 || i >= OM_PRESETS || !om_preset_name(i)) return -9;
    s_moving = 0; s_slot = i; s_page = CHAIN;
    return load_preset(i);
}
int  om_app_duplicate(int pos) { return duplicate(pos); }
void om_app_tuner(int on) { if (on) s_page = TUNER; else if (s_page == TUNER) s_page = CHAIN; }
void om_app_changed(uint32_t now)
{
    s_now = now; s_dirty = 1;
    if (sel_uid() != s_sel_uid) {           /* the selected module moved, or it is gone */
        int i = 0;
        while (i < om_engine_count() && om_engine_node(i)->uid != s_sel_uid) i++;
        if (s_sel_uid && i < om_engine_count()) s_sel = i;
        else { s_moving = 0; if (s_page == PARAMS || s_page == MENU || (s_page == PICKER && s_replace)) s_page = CHAIN; }
    }
    settle();
    s_sel_uid = sel_uid();
}

/* ---- knobs ---------------------------------------------------------------- */
static void param_turn(const om_node_t *n, int d, uint32_t now)
{
    const om_param_t *p = &n->mod->params[s_par];
    int fine = p->type >= OM_P_INT && p->max - p->min <= 20;
    if (!fine && now - s_turn_ms < 35) d *= 5;      /* quick turn = big steps */
    s_turn_ms = now;
    om_engine_set(s_sel, (uint32_t)s_par, om_param_step(p, om_engine_get(s_sel, (uint32_t)s_par), d));
}
static float sys_get(void) { return s_sys == S_INPUT ? om_in_mode : s_sys == S_USB ? om_usb_mode : s_sys == S_BT ? om_bt_mode : s_sys == S_BTVOL ? om_bt_volume : s_sys == S_FOOT ? om_foot_mode : s_sys == S_VIEW ? om_view : om_engine_tempo(); }
static void sys_set(float v)
{
    if (s_sys == S_INPUT) om_in_mode = (uint8_t)v;
    else if (s_sys == S_USB) om_usb_mode = (uint8_t)v;
    else if (s_sys == S_BT) om_bt_mode = (uint8_t)v;
    else if (s_sys == S_BTVOL) om_bt_volume = (uint8_t)v;
    else if (s_sys == S_FOOT) om_foot_mode = (uint8_t)v;
    else if (s_sys == S_VIEW) om_view = (uint8_t)v;
    else om_engine_set_tempo(v);
}
static void back(void)
{
    switch (s_page) {
    case PARAMS:  if (s_ed) { om_engine_set(s_sel, (uint32_t)s_par, s_old); s_ed = 0; } else s_page = CHAIN; break;
    case SYSTEM:  if (s_ed) { sys_set(s_old); s_ed = 0; } else s_page = CHAIN; break;
    case NAMING:  if (s_cur) s_cur--; else s_page = PRESETS; break;
    case SLOT_MENU: case ERASE_ASK: s_page = PRESETS; break;
    case DFU_ASK: s_page = SYSTEM; break;
    default:      s_page = CHAIN; break;
    }
}
static void selector_hold(void)
{
    switch (s_page) {
    case CHAIN: case PARAMS: s_page = MENU; s_item = 0; break;
    case PRESETS: if (om_preset_name(s_slot)) { s_page = SLOT_MENU; s_act = 0; } else open_naming(); break;
    case NAMING:    save_named(); break;
    case ERASE_ASK: note(om_preset_erase(s_slot) ? "Not deleted" : "Deleted"); s_page = PRESETS; break;
    case DFU_ASK:   om_app_request_dfu(); break;
    default:        s_page = CHAIN; break;
    }
}
static void selector(int push, int d, uint32_t now)
{
    const om_node_t *n = om_engine_node(s_sel);
    int count = om_engine_count();
    switch (s_page) {
    case CHAIN:                                 /* position `count` is the + tile */
        if (d) s_sel = clampi(s_sel + d, 0, count < OM_NODES_MAX ? count : count - 1);
        if (push) { if (n) { s_page = PARAMS; s_par = 0; } else { s_replace = 0; s_page = PICKER; } }
        break;
    case PARAMS: {
        int np = n ? (int)n->mod->n_params : 0;
        if (!n) { s_page = CHAIN; break; }
        if (s_par >= np) break;
        if (push) { s_ed = !s_ed; s_old = om_engine_get(s_sel, (uint32_t)s_par); }
        if (d && s_ed) param_turn(n, d, now);
        else if (d) s_par = clampi(s_par + d, 0, np - 1);
        break; }
    case MENU:
        s_item = clampi(s_item + d, 0, M_N - 1);
        if (push) menu_do();
        break;
    case PICKER:
        s_pick = clampi(s_pick + d, 0, (int)om_module_count() - 1);
        if (push) pick_do();
        break;
    case SYSTEM:
        if (push) { if (s_sys == S_DFU) s_page = DFU_ASK; else { s_ed = !s_ed; s_old = sys_get(); } }
        if (d && s_ed) sys_change(d);
        else if (d) s_sys = clampi(s_sys + d, 0, S_N - 1);
        break;
    case PRESETS:
        s_slot = clampi(s_slot + d, 0, OM_PRESETS - 1);
        if (push) { if (om_preset_name(s_slot)) { s_page = CHAIN; load_preset(s_slot); } else open_naming(); }
        break;
    case SLOT_MENU:
        s_act = clampi(s_act + d, 0, 1);
        if (push) { if (s_act) s_page = ERASE_ASK; else open_naming(); }
        break;
    case NAMING:
        if (push) s_cur = (s_cur + 1) % OM_NAME_LEN;
        if (d) {
            const char *p = strchr(LETTERS, s_edit[s_cur]);
            int k = (int)sizeof LETTERS - 1;
            s_edit[s_cur] = LETTERS[((p ? (int)(p - LETTERS) : 0) + d % k + k) % k];
        }
        break;
    case BANK:
        if (d) s_bank = clampi(bank() + d, 0, BANKS - 1);
        if (push) { s_slot = bank() * 3; s_page = PRESETS; }
        break;
    case TUNER: if (push) s_page = CHAIN; break;
    case ERASE_ASK: case DFU_ASK: break;        /* these want a hold */
    }
}
void om_app_event(const om_input_ev_t *ev, uint32_t now)
{
    s_now = now; s_dirty = 1;
    if (ev->type == OM_EV_MASTER) volume(ev->turn);
    else if (ev->type == OM_EV_SELECT) {
        if (s_moving) {
            int to = clampi(s_sel + ev->turn, 0, om_engine_count() - 1);
            if (to != s_sel && !om_engine_move(s_sel, to)) s_sel = to;
        } else selector(0, ev->turn, now);
    }
    else if (ev->key >= OM_FS_A) foot(ev, now);
    else if (ev->type == OM_EV_CLICK) {
        if (s_moving) s_moving = 0;             /* any push puts it down */
        else if (ev->key == OM_PUSH_SELECT) selector(1, 0, now);
        else if (s_page == CHAIN) toggle();
        else back();
    }
    else if (ev->type == OM_EV_HOLD) {
        if (s_moving) s_moving = 0;
        else if (ev->key == OM_PUSH_SELECT) selector_hold();
        else if (s_page == PRESETS) s_page = CHAIN;
        else open_presets();
    }
    settle();
}

/* ---- drawing ------------------------------------------------------------
 * Header 0..23, page 24..146, levels 149..156, volume 160..167. */
#define TOP 26
#define rect om_rect
#define ROWS 5
static uint16_t dark(uint16_t c, int t) { return om_mix(c, RGB(16, 16, 16), t); }
static void lamp(int x, int y, uint16_t c, int on)
{
    if (on) om_disc((float)x, (float)y, 6.5f, om_mix(BG, c, 90));
    om_disc((float)x, (float)y, 4.0f, on ? om_mix(c, 0xffff, 70) : dark(c, 170));
}
static void title(const char *t, const char *right, uint16_t c)
{
    int x = OM_SCR_W - 10;
    if (g_sys && g_sys->bat >= 0) {             /* battery, on every page */
        char b[16];
        int p = g_sys->bat;
        uint16_t k = g_sys->power ? GREEN : p <= 15 ? RED : p <= 30 ? AMBER : DIM;
        x = OM_SCR_W - 33;
        om_ring(x, 6, 22, 12, 3, 1, k); rect(x + 22, 10, 2, 4, k);
        om_rrect(x + 2, 8, 2 + (16 * p + 50) / 100, 8, 1.5f, k);
        snprintf(b, sizeof b, "%d%%", p);
        om_text_r(&om_f13, x - 4, 7, b, k);
        x -= 10 + om_text_w(&om_f13, b);
    }
    om_text_r(&om_f13, x, 7, right, DIM);
    om_text(&om_f17, 10, 6, t, c, x - om_text_w(&om_f13, right) - 18);
}
/* scrolling list: returns the first visible row */
static int first_row(int sel, int n, int vis) { return clampi(sel - vis / 2, 0, n > vis ? n - vis : 0); }
static void row_at(int y, int w, int sel) { if (sel) om_rrect(6, y, w, 23, 6, s_ed ? om_mix(PANEL, AMBER, 60) : PANEL); }
static void more(int f, int n, int rows)        /* where in the list */
{
    if (n <= rows) return;
    int h = 24 * rows - 4, l = h * rows / n;
    om_rrect(OM_SCR_W - 4, TOP + 2, 3, h, 1.5f, PANEL); om_rrect(OM_SCR_W - 4, TOP + 2 + (h - l) * f / (n - rows), 3, l, 1.5f, DIM);
}

/* ---- the board: the chain as pedals on a cable ---- */
#define BOARD_H 92
#define BOARD_MID (TOP + BOARD_H / 2)
#define GAP 22
#define MAP_Y 137
/* the chain in small: a colour and the levels in and out for every module */
#define MAP_X 32
static int map_w(void) { int n = om_engine_count(); return 280 / (n > 8 ? n : 8); }
/* the other main page, all modules at once */
#define TILE_X(i) (6 + (i) % 4 * 78)
#define TILE_Y(i) (TOP + 1 + (i) / 4 * 30)
static float s_scroll;
static const om_image_t *face(const om_module_t *m)
{
    for (const om_image_t *i = om_faces; i->id; i++) if (!strcmp(i->id, m->id)) return i;
    return 0;
}
static int face_w(int i)
{
    const om_node_t *n = om_engine_node(i);
    const om_image_t *f = n ? face(n->mod) : 0;
    return n ? f ? f->w : 70 : 40;
}
static int slots(void) { int n = om_engine_count(); return n < OM_NODES_MAX ? n + 1 : n; }
static int face_x(int i) { int x = GAP - (int)s_scroll; while (i-- > 0) x += face_w(i) + GAP; return x; }
static void draw_face(const om_module_t *m, int x, int mid, int on)
{
    const om_image_t *f = face(m);
    int dim = on ? 0 : 150;
    if (f) { om_image(f, x, mid - f->h / 2, dim); return; }
    uint16_t c = om_mix(cat_color(m->category), OM_FACE_BG, dim), k = om_mix(FG, OM_FACE_BG, dim);      /* a module without a picture */
    om_rrect(x + 3, mid - 40, 64, 84, 6, dark(c, 130)); om_rrect(x + 3, mid - 42, 64, 84, 6, c);
    for (int i = 0; i < 2; i++) om_knob(x + 21 + 28 * i, mid - 22, 10, 0.5f, 0.5f, c, c);
    om_text_c(&om_f13, x + 35, mid + 2, m->name, k, 60); om_disc((float)x + 35, (float)mid + 28, 7, om_mix(k, c, 60));
}
static void chain_title(void)
{
    int pr = om_preset_current();
    char t[48], h[32];
    snprintf(t, sizeof t, "CPU %d%%", om_engine_load_percent());
    if (s_moving) title("Turn to move", t, AMBER);
    else if (om_engine_bypassed()) title("All effects off", t, AMBER);
    else if (pr >= 0) {
        snprintf(h, sizeof h, "        %s%s", om_preset_name(pr), om_preset_modified() ? " *" : "");
        title(h, t, FG);
        om_rrect(8, 3, 28, 18, 5, AMBER); om_text_c(&om_f17, 22, 6, slot_id(pr), BG, 0);
    } else title("OpenMOSAIC", t, FG);
}
static void draw_grid(void)
{
    int count = om_engine_count();
    chain_title();
    for (int i = 0; i <= count && i < OM_NODES_MAX; i++) {
        int x = TILE_X(i), y = TILE_Y(i);
        const om_node_t *n = om_engine_node(i);
        if (i == s_sel) om_rrect(x - 2, y - 2, 78, 30, 6, s_moving ? AMBER : FG);
        if (i == s_sel) om_rrect(x, y, 74, 26, 4, BG);
        if (!n) { om_rrect(x, y, 74, 26, 4, PANEL); om_text_c(&om_f17, x + 37, y + 7, "+", FG, 0); continue; }
        int on = n->enabled && !n->overload && !om_engine_bypassed();
        uint16_t c = cat_color(n->mod->category);
        om_rrect(x, y, 74, 26, 4, on ? dark(c, 70) : dark(c, 200));
        om_text(&om_f13, x + 5, y + 3, n->mod->name, n->overload ? AMBER : on ? 0xffff : DIM, n->foot ? 52 : 66);
        if (n->foot) { char f[2] = { (char)('A' + n->foot - 1), 0 }; om_disc((float)x + 66, (float)y + 8, 6.5f, AMBER); om_text_c(&om_f10, x + 66, y + 4, f, BG, 0); }
    }
}
static void draw_chain(void)
{
    int count = om_engine_count(), all = slots();
    char t[24];
    if (om_view) { draw_grid(); return; }
    chain_title();
    rect(0, TOP - 2, OM_SCR_W, BOARD_H + 4, OM_FACE_BG);
    rect(0, TOP - 2, OM_SCR_W, 1, TRACK); rect(0, TOP + BOARD_H + 1, OM_SCR_W, 1, RGB(8, 8, 8));
    rect(0, BOARD_MID - 6, OM_SCR_W, 4, RGB(8, 8, 8)); rect(0, BOARD_MID - 6, OM_SCR_W, 1, RGB(88, 84, 80));     /* cable */
    for (int i = 0, x = face_x(0); i < all; x += face_w(i) + GAP, i++) {
        const om_node_t *n = om_engine_node(i);
        int w = face_w(i);
        if (x + w < -12 || x > OM_SCR_W + 12) continue;
        if (!n) { om_rrect(x, BOARD_MID - 24, 40, 40, 8, PANEL); om_text_c(&om_f26, x + 20, BOARD_MID - 13, "+", FG, 0); }
        else {
            int on = n->enabled && !n->overload && !om_engine_bypassed();
            draw_face(n->mod, x, BOARD_MID, on);
            om_rrect(x - 11, BOARD_MID - 9, 10, 10, 2, RGB(200, 196, 188)); om_rrect(x + w + 1, BOARD_MID - 9, 8, 10, 2, RGB(200, 196, 188));    /* plugs */
            if (n->foot) { char f[2] = { (char)('A' + n->foot - 1), 0 }; om_disc((float)(x + w - 8), (float)(BOARD_MID + 33), 8.5f, AMBER); om_text_c(&om_f13, x + w - 8, BOARD_MID + 28, f, BG, 0); }
        }
        if (i == s_sel) { int hh = n && face(n->mod) ? face(n->mod)->h : n ? 88 : 44; om_ring(x - 1, n ? BOARD_MID - hh / 2 - 1 : BOARD_MID - 26, w + (n ? 0 : 2), n ? hh : 44, 7, 2, s_moving ? AMBER : FG); }
    }
    /* what is selected, and the whole chain in small */
    const om_node_t *n = om_engine_node(s_sel);
    if (n) {
        lamp(15, 127, n->overload ? AMBER : cat_color(n->mod->category), n->enabled);
        int x = 26 + om_text(&om_f17, 26, 121, n->mod->name, FG, 150);
        om_text(&om_f13, x + 8, 124, n->overload ? "too much for the processor" : n->enabled ? "" : "off", n->overload ? AMBER : DIM, 0);
        snprintf(t, sizeof t, "%d of %d", s_sel + 1, count); om_text_r(&om_f13, OM_SCR_W - 10, 124, t, DIM);
    } else om_text(&om_f17, 10, 122, "Add a module", FG, 0);
    for (int i = 0; i < count; i++) {
        const om_node_t *m = om_engine_node(i);
        int w = map_w(), x = MAP_X + i * w, on = m->enabled && !m->overload && !om_engine_bypassed();
        uint16_t c = cat_color(m->mod->category);
        if (i == s_sel) { om_rrect(x - 2, MAP_Y - 1, w, 23, 3, s_moving ? AMBER : FG); om_rrect(x - 1, MAP_Y, w - 2, 21, 2, BG); }
        rect(x, MAP_Y + 1, w - 4, 3, on ? c : om_mix(c, BG, 180));
    }
}
/* moves on by one picture; 1 = not there yet */
static int scroll_step(void)
{
    float to = 0, total = GAP;
    int all = slots();
    for (int i = 0; i < all; i++) { if (i == s_sel) to = total + (float)face_w(i) * 0.5f - OM_SCR_W * 0.5f; total += (float)(face_w(i) + GAP); }
    if (to > total - OM_SCR_W) to = total - OM_SCR_W;
    if (to < 0) to = 0;
    float d = to - s_scroll;
    if (fabsf(d) < 1.5f) { s_scroll = to; return fabsf(d) > 0.01f; }
    s_scroll += d * 0.45f;
    return 1;
}

/* ---- settings of a module: its knobs, eight at a time ---- */
#define KNOBS 8
static void draw_params(void)
{
    const om_node_t *n = om_engine_node(s_sel);
    char t[40];
    if (!n) return;
    int np = (int)n->mod->n_params, f = s_par / KNOBS * KNOBS, few = np <= 4, cols = np && np < 4 ? np : np == 5 || np == 6 ? 3 : 4;
    uint16_t c = cat_color(n->mod->category), bg = dark(c, 176);
    if (np > KNOBS) snprintf(t, sizeof t, "%d/%d", f / KNOBS + 1, (np + KNOBS - 1) / KNOBS); else t[0] = 0;
    snprintf(t + strlen(t), sizeof t - strlen(t), "%s%s", t[0] ? "   " : "", n->overload ? "too slow" : n->enabled ? "on" : "off");
    char name[40]; snprintf(name, sizeof name, "    %s", n->mod->name);
    title(name, t, FG); lamp(16, 12, n->overload ? AMBER : c, n->enabled);
    rect(0, TOP - 2, OM_SCR_W, 122, bg); rect(0, TOP - 2, OM_SCR_W, 1, c);
    for (int i = f; i < np && i < f + KNOBS; i++) {
        const om_param_t *p = &n->mod->params[i];
        int k = i - f, cw = 316 / cols, x = 2 + k % cols * cw + cw / 2, y = few ? 40 : 26 + k / cols * 60, sel = i == s_par, ed = sel && s_ed, r = few ? 28 : 15;
        uint16_t box = ed ? om_mix(bg, AMBER, 70) : om_mix(bg, 0xffff, 44), b = sel ? box : bg;
        if (sel) { om_rrect(x - cw / 2 + 1, y - 1, cw - 2, few ? 90 : 59, 7, box); if (ed) om_ring(x - cw / 2 + 1, y - 1, cw - 2, few ? 90 : 59, 7, 2, AMBER); }
        om_text_c(&om_f13, x, y + 2, p->name, sel ? FG : DIM, cw - 6);
        int ky = y + (few ? 17 : 14) + r;
        float v = om_param_to_norm(p, n->value[i]);
        if (p->type == OM_P_BOOL) {
            int on = v > 0.5f;
            om_rrect(x - 17, ky - 9, 34, 18, 9, on ? om_mix(c, 0xffff, 50) : om_mix(bg, 0, 110)); om_disc((float)x + (on ? 8.0f : -8.0f), (float)ky, 7, on ? 0xffff : DIM);
        } else om_knob(x, ky, r, v, p->min < 0 && p->max > 0 && p->type != OM_P_ENUM ? om_param_to_norm(p, 0) : 0, ed ? AMBER : sel ? FG : om_mix(c, 0xffff, 90), b);
        om_engine_text(s_sel, (uint32_t)i, t, sizeof t);
        if (few) om_text_c(&om_f17, x, y + 75, t, ed ? AMBER : FG, cw - 4); else om_text_c(&om_f13, x, y + 45, t, ed ? AMBER : sel ? FG : DIM, cw - 4);
    }
    if (!np) om_text_c(&om_f17, 160, 76, "No settings", DIM, 0);
}
static void draw_list(int sel, int n, int rows, const char *(*name)(int), const char *(*info)(int))
{
    int f = first_row(sel, n, rows);
    for (int i = f; i < n && i < f + rows; i++) {
        int y = TOP + (i - f) * 24;
        const char *r = info ? info(i) : "";
        row_at(y, OM_SCR_W - 14, i == sel);
        om_text(&om_f17, 16, y + 6, name(i), i == sel ? FG : DIM, 284 - om_text_w(&om_f17, r));
        om_text_r(&om_f17, OM_SCR_W - 18, y + 6, r, i != sel ? DIM : AMBER);
    }
    more(f, n, rows);
}
static void draw_picker(void)
{
    int n = (int)om_module_count(), f = first_row(s_pick, n, ROWS);
    const om_module_t *m = om_module_at((unsigned)s_pick);
    title(s_replace ? "Replace with" : "Add a module", m->category, FG);
    for (int i = f; i < n && i < f + ROWS; i++) {
        const om_module_t *k = om_module_at((unsigned)i);
        int y = TOP + (i - f) * 24;
        row_at(y, 164, i == s_pick);
        om_rrect(14, y + 6, 5, 11, 2, cat_color(k->category));
        om_text(&om_f17, 26, y + 6, k->name, i == s_pick ? FG : DIM, 138);
    }
    om_rrect(176, TOP, 136, 118, 8, OM_FACE_BG);
    const om_image_t *p = face(m);
    draw_face(m, 244 - (p ? p->w : 70) / 2, TOP + 59, 1);
}
static const char *menu_name(int i) { return s_menu[i]; }
static const char *menu_info(int i)
{
    static const char *const F[4] = { "none", "A", "B", "C" };
    const om_node_t *n = om_engine_node(s_sel);
    return i == M_FOOT && n ? F[n->foot] : "";
}
static const char *slot_menu_name(int i) { return s_slot_menu[i]; }
static const char *sys_name(int i)
{
    static const char *const N[S_N] = { "Guitar input", "Computer sound", "Bluetooth", "Bluetooth volume", "Tempo", "A B C switches", "Main page", "Firmware update" };
    return N[i];
}
static const char *preset_name(int i)
{
    static char t[28];
    const char *n = om_preset_name(i);
    snprintf(t, sizeof t, "%s   %s", slot_id(i), n ? n : "empty"); return t;
}
static const char *preset_info(int i)
{
    if (!om_preset_name(i)) return i == s_slot ? "push = save" : "";
    return i != om_preset_current() ? "" : om_preset_modified() ? "changed" : "loaded";
}
static const char *sys_val(int i)
{
    static const char *const IN[] = { "Left", "Right", "Stereo", "Left+Right", "Off" };
    static char t[16];
    if (i == S_INPUT) return IN[om_in_mode];
    if (i == S_USB) return om_usb_mode == OM_USB_FX ? "Through FX" : "Direct";
    if (i == S_BT) return om_bt_mode == OM_BT_FX ? "Through FX" : om_bt_mode ? "Direct" : "Off";
    if (i == S_BTVOL) { snprintf(t, sizeof t, "%d%%", om_bt_volume); return t; }
    if (i == S_FOOT) return om_foot_mode ? "Presets" : "Stomp";
    if (i == S_VIEW) return om_view ? "Grid" : "Pedals";
    if (i == S_TEMPO) { snprintf(t, sizeof t, "%d BPM", (int)(om_engine_tempo() + 0.5f)); return t; }
    return "";
}

/* ---- LEDs ------------------------------------------------------------------ */
#define LED_ON  40              /* of 255: these are very bright */
#define LED_DIM 5
static void led(uint8_t *o, uint16_t c, int level)
{
    int v[3] = { c >> 11 << 3, (c >> 5 & 63) << 2, (c & 31) << 3 }, lo = 255, hi = 0;
    for (int i = 0; i < 3; i++) { if (v[i] < lo) lo = v[i]; if (v[i] > hi) hi = v[i]; }
    for (int i = 0; i < 3; i++) o[i] = (uint8_t)(hi > lo ? (v[i] - lo) * level / (hi - lo) : level);     /* full colour, no white in it */
}
void om_app_leds(uint8_t rgb[3][3], uint32_t now)
{
    memset(rgb, 0, 9);
    if (s_page == TUNER) {
        if (s_tnote < 0) return;
        if (fabsf(s_cents) < 3) led(rgb[1], GREEN, LED_ON);
        else led(rgb[s_cents < 0 ? 0 : 2], AMBER, LED_ON);
        return;
    }
    if (s_page == BANK || om_foot_mode) {
        for (int k = 0; k < 3; k++) {
            int i = bank() * 3 + k;
            if (om_preset_name(i)) led(rgb[k], ACCENT, i == om_preset_current() ? LED_ON : LED_DIM);
        }
        return;
    }
    for (int k = 0; k < 3; k++) {
        const om_node_t *lit = 0;
        int any = 0;
        for (int i = 0; i < om_engine_count(); i++) {
            const om_node_t *n = om_engine_node(i);
            if (n->foot != k + 1) continue;
            any = 1;
            if (!lit && n->enabled && !n->overload) lit = n;
        }
        if (!any && k == 0) { if (om_engine_bypassed()) led(rgb[0], RED, LED_ON); continue; }
        if (!any && k == 1) {
            uint32_t beat = (uint32_t)(60000.0f / om_engine_tempo());
            if ((now - s_tap[0]) % beat < 60) led(rgb[1], AMBER, LED_ON);
            continue;
        }
        if (!any) { const om_node_t *n = om_engine_node(s_sel); if (n && n->enabled && !n->overload) lit = n; }
        if (lit && !om_engine_bypassed()) led(rgb[k], cat_color(lit->mod->category), LED_ON);
    }
}

static void hint(const char *t) { om_text(&om_f13, 12, 133, t, DIM, 296); }
static void draw_bank(void)
{
    char t[24];
    int b = bank();
    snprintf(t, sizeof t, "Bank %d", b + 1); title(t, "", FG);
    for (int k = 0; k < 3; k++) {               /* side by side, like the switches */
        int i = b * 3 + k, x = 6 + k * 104, cur = i == om_preset_current();
        const char *n = om_preset_name(i);
        char c[2] = { (char)('A' + k), 0 }, a[OM_NAME_LEN + 1];
        om_rrect(x, TOP + 2, 100, 98, 9, cur ? AMBER : PANEL);
        om_disc((float)x + 50, TOP + 33, 20, cur ? BG : n ? AMBER : TRACK); om_text_c(&om_f26, x + 50, TOP + 24, c, cur ? AMBER : n ? BG : DIM, 0);
        uint16_t fg = cur ? BG : n ? FG : DIM;
        const char *sp = n && om_text_w(&om_f17, n) > 92 ? strchr(n, ' ') : 0;
        if (sp) {                               /* two lines */
            snprintf(a, sizeof a, "%.*s", (int)(sp - n), n);
            om_text_c(&om_f17, x + 50, TOP + 62, a, fg, 92); om_text_c(&om_f17, x + 50, TOP + 81, sp + 1, fg, 92);
        } else om_text_c(&om_f17, x + 50, TOP + 71, n ? n : "empty", fg, 92);
    }
    hint("Press A, B or C.   A+B, B+C: other bank");
}
/* the whole screen changes colour, to be seen from above */
static void draw_tuner(void)
{
    static const char *const N[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    static uint32_t seen;
    char t[32];
    float cents, hz = om_tuner_pitch();
    if (hz > 0) {
        int n = om_tuner_note(hz, &cents);
        s_cents = n == s_tnote ? s_cents + 0.35f * (cents - s_cents) : cents;      /* calm needle */
        s_tnote = n; seen = s_now;
    } else if (s_now - seen > 1200) s_tnote = -1;
    int ok = s_tnote >= 0 && fabsf(s_cents) < 3;
    uint16_t bg = s_tnote < 0 ? BG : ok ? RGB(32, 136, 72) : RGB(208, 104, 24), fg = 0xffff, soft = om_mix(bg, 0xffff, 150);
    rect(0, 0, OM_SCR_W, OM_SCR_H, bg);
    om_text(&om_f17, 10, 6, "Tuner", fg, 0); om_text_r(&om_f13, OM_SCR_W - 10, 7, "output muted", soft);
    for (int i = -5; i <= 5; i++) om_rrect(159 + i * 27, i ? 126 : 118, 3, i ? 16 : 30, 1.5f, i ? soft : fg);
    if (s_tnote < 0) om_text_c(&om_f26, 160, 62, "Play one string", DIM, 0);
    else {
        const char *nm = N[s_tnote % 12];
        int w = om_text_w(&om_f90, nm);
        om_text(&om_f90, 160 - w / 2, 34, nm, fg, 0);
        snprintf(t, sizeof t, "%d", s_tnote / 12 - 1); om_text(&om_f26, 164 + w / 2, 82, t, soft, 0);
        om_rrect(156 + (int)(s_cents * 2.7f), 112, 9, 42, 4.5f, fg);
        if (!ok) om_text_c(&om_f26, s_cents < 0 ? 50 : 270, 58, s_cents < 0 ? "flat" : "sharp", fg, 0);
        int d = (int)(s_cents + (s_cents < 0 ? -0.5f : 0.5f));
        snprintf(t, sizeof t, ok ? "in tune" : "%s%d cents", d > 0 ? "+" : "", d); om_text_c(&om_f13, 160, 157, t, fg, 0);
    }
    s_dirty = 1;                                /* keep moving */
}

int om_app_draw(uint16_t *px, int stride, const om_sys_t *sys, int force)
{
    static uint32_t last_s;
    char t[64];
    s_now = sys->seconds * 1000u > s_now ? sys->seconds * 1000u : s_now;
    if (s_note[0] && (int32_t)(s_now - s_note_until) >= 0) { s_note[0] = 0; s_dirty = 1; }
    if (sys->seconds != last_s) { last_s = sys->seconds; s_dirty = 1; }     /* CPU load, status */
    if (s_page == CHAIN && scroll_step()) s_dirty = 1;
    if (!s_dirty && !force) return 0;
    s_dirty = 0;
    if (force) while (scroll_step()) ;
    om_gfx_target(px, stride); g_sys = sys;
    rect(0, 0, OM_SCR_W, OM_SCR_H, BG);
    switch (s_page) {
    case CHAIN:  draw_chain(); break;
    case PARAMS: draw_params(); break;
    case MENU: {
        const om_node_t *n = om_engine_node(s_sel);
        title(n ? n->mod->name : "Chain", "", FG); draw_list(s_item, M_N, ROWS, menu_name, menu_info); break; }
    case PICKER: draw_picker(); break;
    case SYSTEM: {
        static const char *const BT[] = { "", "", "Bluetooth waiting", "Bluetooth connected", "Bluetooth playing" };
        title("System", !sys->codec ? "no codec" : BT[sys->bt <= OM_BT_PLAYING ? sys->bt : 0], sys->codec ? FG : RED); draw_list(s_sys, S_N, 4, sys_name, sys_val);
        snprintf(t, sizeof t, "USB %s%s%s   drops %d   late %d   up %d:%02d", sys->usb ? "on" : "off", sys->play ? " play" : "", sys->rec ? " rec" : "",
                 (int)sys->drops, (int)sys->late, (int)(sys->seconds / 60), (int)(sys->seconds % 60));
        hint(t); break; }
    case PRESETS:
        title("Presets", "", FG); draw_list(s_slot, OM_PRESETS, 4, preset_name, preset_info);
        hint(om_preset_name(s_slot) ? "SELECTOR: push to load, hold to save or delete" : "SELECTOR: push to save here"); break;
    case NAMING: {
        const char *old = om_preset_name(s_slot);
        snprintf(t, sizeof t, "Save as preset %s", slot_id(s_slot)); title(t, "", FG);
        for (int i = 0; i < OM_NAME_LEN; i++) {
            char c1[2] = { s_edit[i], 0 };
            int x = 10 + i * 300 / OM_NAME_LEN;
            om_rrect(x, 32, 300 / OM_NAME_LEN - 2, 34, 4, i == s_cur ? AMBER : PANEL);
            om_text_c(&om_f26, x + 150 / OM_NAME_LEN - 1, 40, c1, i == s_cur ? BG : FG, 0);
        }
        om_text(&om_f17, 12, 80, "SELECTOR: turn = letter, push = next", DIM, 300);
        om_text(&om_f17, 12, 101, "Hold SELECTOR to save", AMBER, 0); om_text_r(&om_f17, 308, 101, "MASTER: back", DIM);
        if (old) { snprintf(t, sizeof t, "Replaces \"%s\"", old); om_text(&om_f13, 12, 125, t, AMBER, 296); }
        break; }
    case SLOT_MENU: title(preset_name(s_slot), "", FG); draw_list(s_act, 2, ROWS, slot_menu_name, 0); break;
    case BANK: draw_bank(); break;
    case TUNER: draw_tuner(); break;
    case ERASE_ASK:
        title("Delete preset?", "", AMBER);
        om_text(&om_f26, 16, 48, preset_name(s_slot), FG, 290);
        om_text(&om_f17, 16, 98, "Hold SELECTOR to delete", AMBER, 0); om_text(&om_f17, 16, 120, "Push MASTER to go back", DIM, 0); break;
    case DFU_ASK:
        title("Firmware update", "", AMBER);
        om_text(&om_f17, 16, 44, "The pedal restarts and waits for", FG, 0); om_text(&om_f17, 16, 65, "new firmware over USB.", FG, 0);
        om_text(&om_f17, 16, 98, "Hold SELECTOR to restart", AMBER, 0); om_text(&om_f17, 16, 120, "Push MASTER to go back", DIM, 0); break;
    }
    if (s_note[0]) {
        int w = om_text_w(&om_f17, s_note) + 32, x = (OM_SCR_W - w) / 2;
        om_rrect(x - 2, 60, w + 4, 38, 10, RGB(8, 8, 8)); om_rrect(x, 62, w, 34, 8, FG); om_text_c(&om_f17, 160, 73, s_note, BG, 0);
    }
    if (s_page == TUNER) return 1;
    om_text(&om_f10, 10, 160, "VOL", DIM, 0);
    om_rrect(40, 160, 200, 7, 3.5f, TRACK);
    om_rrect(40, 160, om_volume ? 7 + om_volume * 193 / 100 : 0, 7, 3.5f, FG);
    om_text_r(&om_f10, OM_SCR_W - 10, 160, om_foot_mode ? "PRESETS" : "STOMP", om_foot_mode ? AMBER : DIM);    /* what A B C do */
    om_app_meters(px, stride, sys);
    return 1;
}

static int db_px(float p, int w)        /* -60..0 dBFS */
{
    float v = p > 0.001f ? 1.0f + log10f(p) / 3.0f : 0;
    return clampi((int)(v * (float)w), 0, w);
}
static uint16_t level_color(float p) { return p >= 1.0f ? RED : p > 0.5f ? AMBER : GREEN; }
static float fall(float *h, float v) { return *h = v > *h ? v : *h * 0.8f; }
static void bar(int x, int y, int w, int l, uint16_t c) { om_rrect(x, y, w, 7, 3.5f, TRACK); if (l > 3) om_rrect(x, y, l, 7, 3.5f, c); }
/* under the message in the middle of the screen */
#define NOTE_W (om_text_w(&om_f17, s_note) + 36)
#define NOTE_Y 60
#define NOTE_H 38
static int covered(int x, int y, int w, int h)
{
    int nw = s_note[0] ? NOTE_W : 0, nx = (OM_SCR_W - nw) / 2;
    return nw && x < nx + nw && x + w > nx && y < NOTE_Y + NOTE_H && y + h > NOTE_Y;
}
/* board: level into every pedal on its left, out of it on its right */
static void face_meters(void)
{
    static float hold[OM_NODES_MAX][2];
    const int h = 76, y = BOARD_MID - h / 2, mw = map_w();
    for (int i = 0; i < om_engine_count(); i++) {
        const om_node_t *n = om_engine_node(i);
        int x = face_x(i), w = face_w(i), on = x + w > 0 && x < OM_SCR_W;
        for (int k = 0; k < 2; k++) {
            float v = fall(&hold[i][k], k ? n->out : n->in);
            int l = db_px(v, h), px = k ? x + w + 1 : x - 5;
            if (om_view) {                          /* grid: two lines in every tile */
                int tx = TILE_X(i) + 5, ty = TILE_Y(i) + 16 + k * 5, tl = db_px(v, 64);
                if (covered(tx, ty, 64, 4)) continue;
                rect(tx, ty, 64, 4, RGB(16, 16, 16)); rect(tx, ty, tl, 4, n->clip ? RED : level_color(v));
                continue;
            }
            int mx = MAP_X + i * mw, my = MAP_Y + 5 + k * 9, ml = db_px(v, mw - 4);
            rect(mx, my, mw - 4, 6, TRACK); rect(mx, my, ml, 6, n->clip ? RED : level_color(v));
            if (!on || covered(px, y, 4, h)) continue;
            rect(px, y, 4, h - l, RGB(16, 16, 16)); rect(px, y + h - l, 4, l, n->clip ? RED : level_color(v));
        }
    }
}
/* settings page: the module's own levels in place of the pedal's */
static void node_meters(const om_node_t *n)
{
    static float hold[2], red; static const om_node_t *was; static int clip;
    char t[8];
    int gr = n->mod->reduction != 0, w = gr ? 60 : 80;
    if (was != n || (clip && !n->clip)) { hold[0] = hold[1] = red = 0; was = n; }
    clip = n->clip;
    rect(0, OM_METER_Y - 1, OM_SCR_W, 10, BG);
    for (int i = 0; i < 2; i++) {
        float v = fall(&hold[i], i ? n->out : n->in);
        int x = i ? (gr ? 130 : 200) : gr ? 26 : 40, l = db_px(v, w), db = v > 0.001f ? (int)floorf(20.0f * log10f(v) + 0.5f) : -60;
        om_text(&om_f10, x - (i ? 26 : gr ? 16 : 30), OM_METER_Y, i ? "OUT" : "IN", n->clip ? RED : DIM, 0);
        bar(x, OM_METER_Y, w, l, level_color(v));
        if (!gr) { snprintf(t, sizeof t, db > 0 ? "+%d" : "%d", db); om_text(&om_f10, x + w + 5, OM_METER_Y, t, v >= 1.0f ? RED : DIM, 0); }
    }
    if (gr) {                                   /* gain reduction grows from the right, 0..24 dB */
        red = n->red > red ? n->red : red + 0.4f * (n->red - red);
        int l = clampi((int)(red * 62.0f / 24.0f + 0.5f), 0, 62), db = clampi((int)(red + 0.5f), 0, 60);
        om_text(&om_f10, 204, OM_METER_Y, "GR", DIM, 0);
        bar(222, OM_METER_Y, 62, 0, FG); if (l > 1) om_rrect(284 - l, OM_METER_Y, l, 7, 3.5f, AMBER);
        snprintf(t, sizeof t, db ? "-%d" : "%d", db); om_text(&om_f10, 289, OM_METER_Y, t, FG, 0);
    }
}
/* Draws only what moves, over the last picture. */
int om_app_meters(uint16_t *px, int stride, const om_sys_t *sys)
{
    static float hold[2];
    float in = om_in_mode == OM_IN_OFF ? 0 : om_in_mode == OM_IN_LEFT ? sys->in_l : om_in_mode == OM_IN_RIGHT ? sys->in_r : sys->in_l > sys->in_r ? sys->in_l : sys->in_r;
    float v[2] = { in, sys->out };
    static const char *const N[2] = { "IN", "OUT" };
    om_gfx_target(px, stride);
    if (s_page == TUNER) return OM_METER_Y;
    if (s_page == PARAMS && om_engine_node(s_sel)) { node_meters(om_engine_node(s_sel)); return OM_METER_Y - 1; }
    if (s_page == CHAIN && !om_view && om_engine_count()) {     /* the first and the last module show the pedal's own levels */
        for (int i = 0; i < 2; i++) {
            fall(&hold[i], v[i]);
            rect(6, MAP_Y + 4 + i * 9, 23, 8, BG);
            om_text(&om_f10, 8, MAP_Y + 4 + i * 9, N[i], hold[i] >= 0.98f ? RED : DIM, 0);
        }
        face_meters();
        return TOP;
    }
    rect(0, OM_METER_Y - 1, OM_SCR_W, 10, BG);
    for (int i = 0; i < 2; i++) {
        fall(&hold[i], v[i]);
        int x = i ? 200 : 40;
        om_text(&om_f10, i ? x - 27 : 10, OM_METER_Y, N[i], DIM, 0);
        bar(x, OM_METER_Y, i ? 110 : 120, db_px(hold[i], i ? 110 : 120), hold[i] >= 0.98f ? RED : hold[i] > 0.5f ? AMBER : GREEN);
    }
    if (s_page != CHAIN) return OM_METER_Y - 1;
    face_meters();
    return TOP;
}
