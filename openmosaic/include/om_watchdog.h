/*
 * OpenMOSAIC — watchdog + boot/DFU latch.
 *
 * Mirrors the stock firmware's two independent mechanisms (recovered from the
 * stock os):
 *
 *  1. SoC hardware watchdog (WDT @ 0x19000000). The bootloader arms a ~12 s
 *     reset and hands off with the counter running; the app must keep kicking
 *     it, so a runtime hang reboots the pedal.
 *
 *  2. A persistent boot/DFU latch: one byte in the RTC retention domain
 *     (0x19030100, survives reset). High nibble = DFU/boot-mode request,
 *     low nibble = boot-attempt counter (the bootloader's 3-strike rollback).
 *
 * The safe-flash contract: confirm the boot LATE — only once USB + MIDI are
 * verified up — so a build with broken USB still counts as a failed boot and
 * the bootloader auto-falls-back to DFU after 3 tries.
 */
#ifndef OM_WATCHDOG_H
#define OM_WATCHDOG_H

#include <stdint.h>

/* Start kicking the (bootloader-armed) hardware watchdog. Call once early,
 * then call om_wdt_kick() well inside the reset window (<12 s). */
void om_wdt_start_kicking(void);

/* Feed the watchdog. Safe to call every main-loop iteration. */
void om_wdt_kick(void);

/* Mark this boot good: clears the DFU-request nibble in the RTC latch and
 * resets the boot-attempt counter. Call ONLY after USB enumeration + MIDI are
 * confirmed healthy — never earlier. */
void om_boot_confirm(void);

/* Request the bootloader stay in DFU on next reset, then reset. Does not
 * return. This is the firmware side of the MIDI enter-DFU command. */
void om_enter_dfu(void);

/* Read the raw RTC latch byte (diagnostics): high nibble = DFU request,
 * low nibble = boot-attempt counter. */
uint8_t om_boot_latch_read(void);

#endif /* OM_WATCHDOG_H */
