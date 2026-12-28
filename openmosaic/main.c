/*
 * OpenMOSAIC — open-source firmware for the Livtra MOSAIC pedal (ArtInChip D13x).
 * Modular: any effect, any number of times, in any order (include/om_module.h).
 * Built on the stock Luban-lite RT-Thread + ArtInChip C BSP.
 */
#include <rtthread.h>
#include "om_engine.h"
#include "om_io.h"
#include "om_usb.h"
#include "om_console.h"
#include "om_midi.h"
#include "om_remote.h"
#include "om_watchdog.h"
#include "om_ui.h"
#include "om_app.h"
#include "om_preset.h"
#include "om_ir.h"
#include "om_nam.h"

#define OM_SR 48000.0f

/* Watchdog handoff switch.
 *   0 = TEST mode: never confirm the boot, never kick. The bootloader's armed
 *       ~12 s watchdog always fires -> after 3 strikes the pedal auto-returns
 *       to DFU. Guarantees recoverability while we verify USB on hardware.
 *   1 = NORMAL: confirm after USB enumerates, then kick for hang protection. */
#ifndef OM_WDT_HANDOFF
#define OM_WDT_HANDOFF 1
#endif

/* Nanocore control messages (incl. enter-DFU) from USB-MIDI. */
static void midi_cb(const om_midi_msg_t *m, void *user)     /* user: not 0 = over Bluetooth */
{
    switch (m->type) {
    case OM_MIDI_ENTER_DFU:
        rt_kprintf("[openmosaic] enter-DFU requested\n");
        om_ui_show_dfu();
        om_enter_dfu();  /* set RTC latch + reset -> bootloader stays in DFU */
        break;
    case OM_MIDI_DEBUG:
        om_usb_debug(m->payload[0]);
        om_ui_midi_event(m->payload[0] ? "USB debug on" : "USB debug off");
        break;
    case OM_MIDI_REMOTE:
        om_remote_post(m->payload, m->payload_len, user != 0);
        break;
    case OM_MIDI_HEARTBEAT:
        om_ui_midi_event("app online");
        break;  /* keep-alive */
    case OM_MIDI_NC_CMD:
        rt_kprintf("[openmosaic] NC cmd 0x%02x (%d bytes)\n", m->nc_cmd, m->payload_len);
        om_ui_midi_event("command");
        break;
    default:
        break;
    }
}

/* Notes, controllers, program changes from USB (interrupt) and Bluetooth (thread). */
static void midi_channel(uint8_t status, uint8_t d1, uint8_t d2)
{
    om_engine_midi(status, d1, d2);
    om_midi_post(status, d1, d2, rt_tick_get());
}

/* Watchdog thread — two phases:
 *   Pre-confirm: do NOT kick. Let the bootloader's armed ~12 s watchdog run.
 *     If USB enumerates in time -> confirm (clear rollback) and begin kicking.
 *     If USB never comes up -> the watchdog fires -> reset -> after the
 *     bootloader's 3 strikes it stays in DFU. This is the fail-safe: a build
 *     with broken USB must NOT be kept alive, or there is no way back to DFU.
 *   Post-confirm: kick continuously so a runtime hang reboots the pedal.
 * On battery and on the charging screen there is no USB host. Then the boot counts as good after 8 s with
 * the codec running and the screen thread alive, because "System > Firmware
 * update" on the pedal still leads to DFU. */
static int standalone_ok(void)
{
    static uint32_t ui, blocks;
    om_audio_stats_t a;
    int ok;
    if (rt_tick_get() < 8 * RT_TICK_PER_SECOND) return 0;
    if (om_ui_charging) { ok = ui && om_ui_alive != ui; ui = om_ui_alive; return ok; }
    om_audio_get_stats(&a);
    ok = a.codec && a.blocks != blocks && ui && om_ui_alive != ui;
    blocks = a.blocks; ui = om_ui_alive;
    return ok;
}

static void wdt_thread(void *arg)
{
    (void)arg;
    int confirmed = 0, announced = 0;
    for (;;) {
#if OM_WDT_HANDOFF
        if (confirmed) {
            om_wdt_kick();                 /* runtime hang protection */
            rt_thread_mdelay(2000);
        } else if (om_usb_is_configured() || standalone_ok()) {
            om_boot_confirm();             /* clear rollback, THEN start kicking */
            om_wdt_kick();
            confirmed = 1;
            om_ui_boot_confirmed();
            rt_kprintf("[openmosaic] boot confirmed; rollback cleared\n");
        } else {
            rt_thread_mdelay(200);         /* let the bootloader watchdog fire */
        }
#else
        /* TEST mode: never confirm, never kick. Just report USB state over UART
         * so we can see whether enumeration happens before the watchdog resets.
         * The pedal will reset ~12 s and auto-return to DFU after 3 strikes. */
        (void)confirmed;
        if (!announced && om_usb_is_configured()) {
            announced = 1;
            rt_kprintf("[openmosaic] USB ENUMERATED (test mode; no handoff)\n");
        }
        rt_thread_mdelay(200);
#endif
    }
}

int main(void)
{
    om_console_start();                    /* before anything sleeps, see there */
    rt_kprintf("\n=== OpenMOSAIC booting ===\n");
    rt_kprintf("[openmosaic] wdt handoff = %d (0=test/no-handoff)\n", OM_WDT_HANDOFF);

    /* Do NOT kick the watchdog yet — the wdt thread starts kicking only after
     * the boot is confirmed (USB up), so a broken build falls back to DFU. */

    om_engine_init(OM_SR);
    /* Charger connected while switched off: only show the charge. The power button
     * restarts into the pedal; without it, unplugging switches off. USB stays
     * off too: to the computer the pedal is not there until it is switched on. */
    om_ui_charging = om_power_plugged_in();
    if (!om_ui_charging) {
        om_input_start();
        rt_thread_mdelay(5);                /* pull-ups settle */
        om_ir_mount();
        om_nam_mount();
        /* A saved chain that crashes the pedal must not lock the user out: after two
         * failed starts, or with SELECTOR held at power-on, begin with the default. */
        int restored = om_state_restore(om_input_raw() >> OM_PUSH_SELECT & 1);
        rt_kprintf("[openmosaic] %s\n", restored > 0 ? "last chain restored" : restored ? "SAFE START, default chain" : "default chain");
        if (restored < 0) om_app_note("Safe start: basic chain");
    }

    om_usb_cfg_t ucfg = {
        .channel_msg = midi_channel,
        .midi_handler = midi_cb, .midi_user = RT_NULL,
    };
    if (!om_ui_charging) {
        int rc = om_usb_init(&ucfg);
        rt_kprintf("[openmosaic] usb init rc=%d (VID 33c3 PID 1302, UAC1 + MIDI)\n", rc);
    }

    rt_thread_t wt = rt_thread_create("om_wdt", wdt_thread, RT_NULL, 1024, 8, 10);
    if (wt) rt_thread_startup(wt);

    rt_kprintf("[openmosaic] %d modules known, %d in the chain\n", om_module_count(), om_engine_count());
    rt_kprintf("=== OpenMOSAIC ready ===\n");

    if (!om_ui_charging) { om_audio_start(); om_bt_start(midi_cb, midi_channel); }
    /* Last, so a display problem cannot keep USB (and DFU entry) from starting. */
    om_ui_start();
    return 0;
}
