/*
 * Screen and control thread: feeds the controls to om_app.c and copies its
 * picture to the RGB565 framebuffer, which the display engine sends to the
 * ST7789 by itself. The glass shows only lines 35..204 of the 240.
 */
#include <rtthread.h>
#include <stdlib.h>
#include <string.h>
#include "aic_core.h"
#include "artinchip_fb.h"
#include "om_app.h"
#include "om_engine.h"
#include "om_preset.h"
#include "om_store.h"
#include "om_tuner.h"
#include "om_midi.h"
#include "om_remote.h"
#include "om_shutdown.h"
#include "om_gfx.h"
#include "om_ui.h"
#include "om_usb.h"
#include "om_watchdog.h"

#define VIS_Y 35
static struct aicfb_screeninfo s_fb;
static uint16_t *s_back;                    /* drawn here, then copied: no flicker */
static volatile int s_ok, s_confirmed, s_stop;
volatile unsigned int om_ui_alive;
static struct rt_mutex s_lock;              /* one editor of the chain at a time   */

static void show(int y, int h)
{
    for (int j = y; j < y + h; j++)
        memcpy(s_fb.framebuffer + (VIS_Y + j) * s_fb.stride, s_back + j * OM_SCR_W, OM_SCR_W * 2);
    aicos_dcache_clean_range((unsigned long *)(s_fb.framebuffer + (VIS_Y + y) * s_fb.stride), h * s_fb.stride);
}

void cmd_reboot(int argc, char **argv);      /* SDK */
static int s_led_err;
static volatile int s_off;                  /* 1 = switch off (serial command) */
static void centre(const om_font_t *f, int y, const char *s, uint16_t c) { om_gfx_target(s_back, OM_SCR_W); om_text_c(f, OM_SCR_W / 2, y, s, c, 0); }

/* Never returns. Without a charger the power goes away in here (once the button
 * is let go); with one the pedal stays up, shows the charge and waits. */
static void off_screen(void);
static void switch_off(int empty)
{
    om_state_flush();
    om_state_confirm();                     /* switched off on purpose: not a failed start */
    om_boot_confirm();
    om_codec_mute(1);
    s_stop = 1;                             /* the DFU screen may still draw */
    rt_kprintf("[openmosaic] switching off%s\n", empty ? ", battery empty" : "");
    if (s_ok) {
        memset(s_back, 0, OM_SCR_W * OM_SCR_H * 2);
        centre(&om_f26, 72, empty ? "Battery empty" : "Goodbye", 0xffff);
        show(0, OM_SCR_H);
    }
    rt_thread_mdelay(empty ? 1500 : 300);
    off_screen();
}
static void off_screen(void)
{
    char t[24];
    int armed = 0, was = -2;
    uint32_t down = 0, t_draw = 0;
    om_power_release();
    om_leds_off();
    om_usb_stop();
    om_bt_stop();
    for (;;) {
        uint32_t now = rt_tick_get();
        int key = om_power_button(), ext = om_power_external();
        if (!key) { armed = 1; down = 0; }
        else if (armed && !down) down = now | 1;
        else if (armed && now - down >= 100 && ext) { rt_kprintf("[openmosaic] switching on\n"); rt_thread_mdelay(20); cmd_reboot(0, RT_NULL); }
        if (!t_draw || now - t_draw >= 1000) {
            int p = om_battery_percent(), show_p = ext ? p : -1;
            t_draw = now | 1;
            if (s_ok && show_p != was) {
                was = show_p;
                memset(s_back, 0, OM_SCR_W * OM_SCR_H * 2);
                if (ext) {
                    centre(&om_f17, 28, p >= 100 ? "Charged" : "Charging", RGB(88, 212, 120));
                    snprintf(t, sizeof t, "%d%%", p); if (p >= 0) centre(&om_f26, 74, t, 0xffff);
                    om_ring(108, 56, 104, 54, 9, 3, RGB(176, 168, 160)); om_rrect(214, 72, 6, 22, 3, RGB(176, 168, 160));
                    if (p > 0) { om_rrect(113, 61, 10 + 84 * p / 100, 44, 5, RGB(32, 136, 72)); centre(&om_f26, 74, t, 0xffff); }
                    centre(&om_f13, 136, "Power button: switch on", RGB(176, 168, 160));
                }
                show(0, OM_SCR_H);
            }
        }
        om_ui_alive++;
        rt_thread_mdelay(5);
    }
}

volatile int om_ui_charging;
static void ui_thread(void *arg)
{
    uint32_t t_meter = 0, t_bat = 0, first = 1;
    int bat = -1, power = 0, mv = 0;
    char t[40];
    (void)arg;
    if (om_ui_charging) off_screen();
    uint8_t led[3][3], led_was[3][3] = { { 1 } };
    uint32_t t_led = 0;
    while (!s_stop) {
        om_input_ev_t ev;
        uint32_t now = rt_tick_get();
        rt_mutex_take(&s_lock, RT_WAITING_FOREVER);
        while (om_input_get(&ev)) om_app_event(&ev, now);
        for (om_midi_ctl_t m; om_midi_take(&m); ) om_app_midi(m.status, m.d1, m.d2, m.ms);
        om_app_tick(now);
        om_remote_tick(now);
        if (s_confirmed == 1) { s_confirmed = 2; om_state_confirm(); }
        if (om_state_tick(now)) { om_app_note("Chain not saved"); rt_kprintf("[openmosaic] saving the chain failed\n"); }
        if (first || now - t_bat >= 1000) { t_bat = now; bat = om_battery_percent(); mv = om_battery_mv(); power = om_power_external(); }
        om_pwr_t p = om_shutdown_step(now, om_power_button(), mv, power);
        if (p == OM_PWR_HOLDING) om_app_note("Keep holding to switch off");
        if (p == OM_PWR_LOW) { snprintf(t, sizeof t, "Battery low: %d%%", bat < 0 ? 0 : bat); om_app_note(t); }
        if (p == OM_PWR_EMPTY) om_app_note("Battery empty, switching off soon");
        if (now - t_meter >= 40) {
            om_usb_stats_t u; om_audio_stats_t a; om_sys_t s;
            t_meter = now;
            om_usb_get_stats(&u); om_audio_get_stats(&a); om_engine_meters(now);
            s = (om_sys_t){ .usb = om_usb_is_configured(), .codec = a.codec, .play = u.out_open, .rec = u.in_open, .confirmed = s_confirmed,
                            .drops = u.drops, .late = a.late, .seconds = now / RT_TICK_PER_SECOND, .in_l = a.in_l, .in_r = a.in_r, .out = a.out, .bat = bat, .power = power, .bt = om_bt_state() };
            if (!s_ok) ;
            else if (om_app_draw(s_back, OM_SCR_W, &s, first)) show(0, OM_SCR_H);
            else { int y = om_app_meters(s_back, OM_SCR_W, &s); show(y, OM_METER_Y + 9 - y); }
            first = 0;
            om_remote_status(&s, now);
        }
        om_app_leds(led, now);
        rt_mutex_release(&s_lock);
        if (memcmp(led, led_was, sizeof led) || now - t_led >= 1000) {      /* repeated in case of a disturbance */
            memcpy(led_was, led, sizeof led); t_led = now; s_led_err += om_leds_show(led) != 0;
        }
        if (p == OM_PWR_OFF_KEY || p == OM_PWR_OFF_EMPTY || s_off) switch_off(p == OM_PWR_OFF_EMPTY);
        om_ui_alive++;
        rt_thread_mdelay(5);
    }
}

void om_ui_boot_confirmed(void) { s_confirmed = 1; }
void om_ui_midi_event(const char *what) { (void)what; }

void om_ui_show_dfu(void)
{
    om_leds_off();
    if (!s_ok) return;
    s_stop = 1;
    memset(s_back, 0, OM_SCR_W * OM_SCR_H * 2);
    centre(&om_f26, 60, "Update mode", RGB(255, 180, 40));
    centre(&om_f17, 96, "Ready for a firmware update", 0xffff);
    show(0, OM_SCR_H);
}
void om_app_request_dfu(void) { om_ui_show_dfu(); rt_thread_mdelay(50); om_enter_dfu(); }

void om_ui_start(void)
{
    rt_thread_t th;
    rt_mutex_init(&s_lock, "om_ui", RT_IPC_FLAG_PRIO);
    /* aicfb_ioctl() dereferences a null pointer if the driver did not start */
    if (!rt_device_find("aicfb") || aicfb_ioctl(AICFB_GET_SCREENINFO, &s_fb) || !s_fb.framebuffer ||
        s_fb.bits_per_pixel != 16 || !(s_back = aicos_malloc(MEM_CMA, OM_SCR_W * OM_SCR_H * 2)))
        rt_kprintf("[openmosaic] display: no framebuffer\n");
    else {
        memset(s_fb.framebuffer, 0, s_fb.stride * s_fb.height);
        aicos_dcache_clean_range((unsigned long *)s_fb.framebuffer, s_fb.stride * s_fb.height);
        aicfb_ioctl(AICFB_POWERON, RT_NULL);
        s_ok = 1;
        rt_kprintf("[openmosaic] display %dx%d, framebuffer %p\n", s_fb.width, s_fb.height, s_fb.framebuffer);
    }
    th = rt_thread_create("om_ui", ui_thread, RT_NULL, 8192, 18, 10);
    if (th) rt_thread_startup(th);
}

/* ---- serial shell: om ... ------------------------------------------------ */
static void om(int argc, char **argv)
{
    const char *c = argc > 1 ? argv[1] : "";
    int a = argc > 2 ? atoi(argv[2]) : 0, b = argc > 3 ? atoi(argv[3]) : 0;
    char t[40];
    if (!strcmp(c, "key")) {                    /* om key <type> <key> <turn> */
        om_input_inject((om_input_ev_t){ a, b, argc > 4 ? atoi(argv[4]) : 0 }); return;
    }
    if (!strcmp(c, "vol")) { if (a >= 0 && a <= 100) om_volume = a; om_app_touch(); return; }
    if (!strcmp(c, "bat")) { rt_kprintf("battery %d mV %d%% external power %d button %d\n", om_battery_mv(), om_battery_percent(), om_power_external(), om_power_button()); return; }
    if (!strcmp(c, "bt")) { if (argc > 2) om_bt_mode = a < 0 || a > OM_BT_FX ? 0 : a; if (argc > 3 && b >= 0 && b <= 100) om_bt_volume = b; om_app_touch(); om_bt_print(); return; }
    if (!strcmp(c, "midi") && argc > 4) { om_midi_post(a, b, atoi(argv[4]), rt_tick_get()); return; }     /* om midi 176 20 127 */
    if (!strcmp(c, "tuner")) { float hz = om_tuner_pitch(); rt_kprintf("tuner %d, %d mHz\n", om_tuner_on, (int)(hz * 1000)); return; }
    if (!strcmp(c, "off")) { s_off = 1; return; }
    if (!strcmp(c, "dfu")) { om_app_request_dfu(); return; }     /* also works on the charging screen */
    if (!strcmp(c, "leds")) {
        uint8_t v[3][3];
        om_app_leds(v, rt_tick_get());
        for (int i = 0; i < 3; i++) rt_kprintf("%c %02x%02x%02x  ", 'A' + i, v[i][0], v[i][1], v[i][2]);
        rt_kprintf("errors %d\n", s_led_err); return;
    }
    if (!strcmp(c, "state")) { rt_kprintf("%s\n", om_app_state()); return; }
    if (!strcmp(c, "raw")) { rt_kprintf("raw %03x\n", om_input_raw()); return; }
    if (!strcmp(c, "in")) { if (a >= 0 && a <= OM_IN_OFF) om_in_mode = a; return; }
    if (!strcmp(c, "usb")) { om_usb_mode = a ? OM_USB_FX : OM_USB_MIX; return; }
    rt_mutex_take(&s_lock, RT_WAITING_FOREVER);
    if (!strcmp(c, "mods"))
        for (unsigned i = 0; i < om_module_count(); i++) rt_kprintf("%d %s (%s) %s\n", i, om_module_at(i)->id, om_module_at(i)->category, om_module_at(i)->name);
    else if (!strcmp(c, "add") && argc > 2) rt_kprintf("add: %d\n", om_engine_insert(om_module_find(argv[2]), argc > 3 ? b : -1));
    else if (!strcmp(c, "save") && argc > 2) rt_kprintf("save: %d\n", om_preset_save(a - 1, argc > 3 ? argv[3] : ""));
    else if (!strcmp(c, "load") && argc > 2) rt_kprintf("load: %d\n", om_preset_load(a - 1));
    else if (!strcmp(c, "erase") && argc > 2) rt_kprintf("erase: %d\n", om_preset_erase(a - 1));
    else if (!strcmp(c, "presets")) {
        unsigned used, blank, writes;
        om_store_info(&used, &blank, &writes);
        for (int i = 0; i < OM_PRESETS; i++) if (om_preset_name(i)) rt_kprintf("%2d %s%s\n", i + 1, om_preset_name(i), i != om_preset_current() ? "" : om_preset_modified() ? "  (loaded, changed)" : "  (loaded)");
        rt_kprintf("store: %d bytes used, %d blank sectors, %d writes\n", used, blank, writes);
    }
    else if (!strcmp(c, "del")) om_engine_remove(a);
    else if (!strcmp(c, "clear")) while (om_engine_count()) om_engine_remove(0);
    else if (!strcmp(c, "on")) om_engine_enable(a, b);
    else if (!strcmp(c, "set") && argc > 4) om_engine_set(a, b, atoi(argv[4]) * 0.001f);       /* thousandths */
    else {
        om_audio_stats_t s; om_usb_stats_t u;
        om_audio_get_stats(&s); om_usb_get_stats(&u);
        rt_kprintf("codec %d id %04x blocks %d late %d drops %d load %d%% in %d/%d out %d (1e-6)\n", s.codec, om_codec_id, s.blocks, s.late,
                   u.drops, om_engine_load_percent(), (int)(s.in_l * 1e6f), (int)(s.in_r * 1e6f), (int)(s.out * 1e6f));
        for (int i = 0; i < om_engine_count(); i++) {
            const om_node_t *n = om_engine_node(i);
            rt_kprintf("%2d %s %-12s %3d us", i, n->overload ? "SLOW" : n->enabled ? "on  " : "off ", n->mod->id, n->load_us_x16 / 16);
            for (uint32_t k = 0; k < n->mod->n_params; k++) { om_engine_text(i, k, t, sizeof t); rt_kprintf("  %s=%s", n->mod->params[k].name, t); }
            rt_kprintf("\n");
        }
    }
    om_app_touch();
    rt_mutex_release(&s_lock);
}
MSH_CMD_EXPORT(om, OpenMOSAIC: om | mods | add id [pos] | del n | clear | on n 0-1 | set n p thousandths | usb 0-1 | in 0-4 | vol 0-100 | bat | bt [0-2 [vol]] | presets | save n name | load n | erase n | off | dfu | leds | raw | state | tuner | midi status d1 d2 | key type key turn);
