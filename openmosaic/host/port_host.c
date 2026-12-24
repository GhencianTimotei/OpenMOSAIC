#include "om_engine.h"
#include <stdlib.h>
#include <time.h>
void *om_port_alloc(size_t n, om_mem_t w) { (void)w; return calloc(1, n); }
void  om_port_free(void *p) { free(p); }
unsigned long om_port_lock(void) { return 0; }
void  om_port_unlock(unsigned long s) { (void)s; }
extern void test_audio_tick(void);
void  om_port_sleep_ms(int ms) { while (ms--) test_audio_tick(); }
uint32_t om_port_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000000u + t.tv_nsec / 1000); }

/* A flash chip in memory: writing only clears bits, erasing sets a sector.
 * om_fake_power counts down on every write step; at 0 the power is gone. */
#include <string.h>
#include "om_flash.h"
uint8_t om_fake_flash[OM_STORE_SECTORS * OM_FLASH_SECTOR], om_fake_ir[(OM_IR_SECTORS + OM_NAM_SECTORS) * OM_FLASH_SECTOR]; long om_fake_power = -1; int om_fake_erases, om_fake_broken;     /* broken: writes and erases fail and change nothing */
static uint8_t *ir(uint32_t a, uint32_t n) { return a >= OM_IR_BASE && a + n <= OM_IR_BASE + sizeof om_fake_ir ? om_fake_ir + (a - OM_IR_BASE) : 0; }
int om_flash_read(uint32_t a, void *b, uint32_t n)
{
    if (ir(a, n)) { memcpy(b, ir(a, n), n); return 0; }
    a -= OM_STORE_BASE; if (a + n > sizeof om_fake_flash) abort();
    memcpy(b, om_fake_flash + a, n); return 0;
}
int om_flash_write(uint32_t a, const void *b, uint32_t n)
{
    if (ir(a, n)) { if (om_fake_broken) return -1; for (uint32_t i = 0; i < n; i++) ir(a, n)[i] &= ((const uint8_t *)b)[i]; return 0; }
    a -= OM_STORE_BASE; if (a + n > sizeof om_fake_flash) abort();
    if (om_fake_broken) return -1;
    for (uint32_t i = 0; i < n; i++) { if (!om_fake_power) return -1; if (om_fake_power > 0) om_fake_power--; om_fake_flash[a + i] &= ((const uint8_t *)b)[i]; }
    return 0;
}
int om_flash_erase(uint32_t a)
{
    if (ir(a, OM_FLASH_SECTOR)) { if (om_fake_broken) return -1; memset(ir(a, 1), 0xff, OM_FLASH_SECTOR); return 0; }
    a -= OM_STORE_BASE; if (a % OM_FLASH_SECTOR || a >= sizeof om_fake_flash) abort();
    if (!om_fake_power || om_fake_broken) return -1;
    om_fake_erases++;
    for (uint32_t i = 0; i < OM_FLASH_SECTOR; i++) { if (!om_fake_power) return -1; if (om_fake_power > 0 && !(i & 15)) om_fake_power--; om_fake_flash[a + i] = 0xff; }
    return 0;
}
volatile uint8_t om_usb_mode, om_in_mode, om_volume = 100, om_bt_mode, om_bt_volume = 100;
