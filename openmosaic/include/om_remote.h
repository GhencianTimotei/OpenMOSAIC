/*
 * Remote control for a computer or phone app, by MIDI SysEx over USB or
 * Bluetooth. One app at a time; the one on USB wins. The pedal
 * describes its modules and settings, so an app needs no knowledge of them and
 * a newly ported module simply appears there.
 *
 * Every message: F0 7D 'O' 'M' <op> <data...> F7. All data is 7 bit:
 *   u7   one byte                 u14  two bytes, low first
 *   f32  IEEE float as 5 bytes, 7 bits each, low first
 *   str  length (u7), then that many ASCII characters
 *
 * To the pedal                         Answer
 *   01                      hello        41 protocol(u7) name(str) modules(u7) nodes max(u7) presets(u7)
 *                                           check(5 x 7 bit): FNV-1a of all messages 42 and 43, module by
 *                                           module; who has them already need not ask
 *   02 module(u7)           describe     42 module id(str) name(str) category(str) params(u7)
 *                                        then for each param:
 *                                        43 module param type(u7) min max default(f32) name(str) unit(str)
 *                                           labels(u7) label(str)...
 *   03 fresh(u7)            watch        see below; repeat every second with 0. 1 = send everything again, 2 = stop
 *   10 node(u14) param(u7) value(f32)    set
 *   11 node(u14) on(u7)                  on / off
 *   12 module(u7) place(u7)              add; 127 = at the end   47
 *   13 node(u14)                         remove                  47
 *   14 node(u14) place(u7)               move                    47
 *   15 node(u14) switch(u7)              footswitch, 0-3
 *   16 node(u14)                         duplicate               47
 *   20 preset(u7)                        load                    47
 *   21 preset(u7) name(str)              save the chain there    47
 *   22 preset(u7)                        delete                  47
 *   28 key(u7) value(u14)                pedal setting, OM_R_...
 *   30                                   a new impulse response follows  47
 *   31 piece(u7) 18 samples              one of 112 pieces       47
 *        a sample is 16 bit: bits 0-6, 7-13, 14-15
 *   32 place(u7) name(str, up to 15)     save it there           47 (result 66: incomplete or silent)
 *   33 place(u7)                         delete it               47
 *        places count from 0, without the built-in ones
 *   34                                   a new capture (om_nam.h) follows  47
 *   35 piece(u14) 11 weights(f32)        one of 171 pieces       47
 *   36 place(u7) name(str, up to 15)     save it there, takes up to some seconds   47 (66: unusable)
 *   37 place(u7)                         delete it               47
 *   38 preset(u7) from(u14)              read a stored preset    53; the chain stays as it is
 *   39 from(u14) bytes                   a piece of a stored preset, up to 42 bytes  47
 *   3A preset(u7) size(u14) check(u32)   store the pieces there  47 (66: not a preset or incomplete)
 *        bytes come in groups of 7: first their top bits (bit 0 = first byte), then the low 7 bits of each
 *        check: FNV-1a of the bytes, sent like an f32
 *
 * While watched the pedal sends everything once and then what changes, whoever
 * changed it. It stops 3 s after the last "watch", over Bluetooth 1.6 s.
 *   44 count(u7) { node(u14) module(u7) flags(u7) time in us(u14) }...
 *        flags: 1 = on, 2 + 4 = footswitch, 8 = switched off, too slow
 *   46 node(u14) param(u7) value(f32) text(str)
 *   50 current(u7, 0 = none, 1 = first) changed(u7) count(u7) name(str)...
 *   51 built in(u7) count(u7) name(str)...     impulse responses, empty name = empty place
 *   52 count(u7) name(str)...               captures, empty name = empty place
 *   53 preset(u7) size(u14) from(u14) bytes   up to 420 bytes of it; size 0 = empty place
 *   58 value(u14) for each key OM_R_...
 *   5F in left, in right, out (u7, dB + 100), load % (u7), pitch in Hz (f32, 0 = none)
 *   5E count(u7) { in, out (u7, dB + 100), reduction (u7, dB x 2), flags(u7) }...   in the order of the chain
 *        flags: 1 = was above full scale lately, 2 = this module has a reduction meter
 *   47 op(u7) result(u7): 0 = ok, 1-63 = modules missing, from 64 = failed (65: full, 66: memory)
 *
 * A node keeps its number until it is removed; its place can change.
 */
#ifndef OM_REMOTE_H
#define OM_REMOTE_H
#include <stdint.h>
#include "om_app.h"

#define OM_REMOTE_PROTOCOL 1
enum { OM_R_VOLUME, OM_R_INPUT, OM_R_USB, OM_R_FOOT, OM_R_BT, OM_R_BTVOL, OM_R_TEMPO /* x 10 */, OM_R_BYPASS, OM_R_TUNER,
       OM_R_SET_N, OM_R_BATTERY = OM_R_SET_N /* 127 = unknown */, OM_R_POWER, OM_R_BTSTATE, OM_R_N };

void om_remote_post(const uint8_t *op, unsigned n, int wireless);   /* a message without its frame; also from interrupts */
void om_remote_tick(uint32_t now_ms);                   /* control thread, often */
void om_remote_status(const om_sys_t *s, uint32_t now_ms);      /* control thread, about every 40 ms */
void om_remote_reset(int wireless);                     /* this link went away; any context */
unsigned om_remote_take(uint8_t *packets, unsigned max, int wireless);  /* USB-MIDI packets waiting for this link; any context */
void om_remote_kick(void);                              /* provided by the USB side: packets are waiting */
#endif
