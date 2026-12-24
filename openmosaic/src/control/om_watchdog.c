/*
 * OpenMOSAIC — watchdog + boot/DFU latch implementation.
 * Register map and sequences recovered from the stock os.
 */
#include "om_watchdog.h"

/* ---- MMIO ---------------------------------------------------------------- */
#define WDT_BASE        0x19000000u
#define WDT_REG_CTL     (WDT_BASE + 0x000u)   /* bit0 = counter enable        */
#define WDT_REG_RST_THD (WDT_BASE + 0x048u)   /* channel 0 reset threshold  */
#define WDT_REG_OP      (WDT_BASE + 0x0E8u)   /* command register             */

#define WDT_OP_CNT_CLR0 0xA1C55555u           /* feed: write CMD0 then CMD1   */
#define WDT_OP_CNT_CLR1 0xA1CAAAAAu
#define WDT_OP_WR_EN0   0xA1C99999u           /* unlock CTL/threshold writes  */
#define WDT_OP_WR_EN1   0xA1C66666u
#define WDT_CNT_EN      0x1u

/* RTC retention latch — survives reset. */
#define RTC_LATCH       0x19030100u           /* hi nibble=DFU req, lo=count  */
#define RTC_LATCH_LOCK  0x190300FCu           /* write 0xAC to unlock, 0 lock */
#define RTC_UNLOCK_MAGIC 0xACu

/* The bootloader's own start counter: magic, value, check byte. Bits 0-1 count
 * the starts; at 3 it stays in update mode. Stock clears it at 0x400498d0. */
#define RTC_BOOT_MAGIC  0x19030104u
#define RTC_BOOT_VALUE  0x19030108u
#define RTC_BOOT_CHECK  0x1903010Cu

static inline void     wr32(uint32_t a, uint32_t v) { *(volatile uint32_t *)a = v; }
static inline uint32_t rd32(uint32_t a)             { return *(volatile uint32_t *)a; }
static inline void     wr8 (uint32_t a, uint8_t  v) { *(volatile uint8_t  *)a = v; }
static inline uint8_t  rd8 (uint32_t a)             { return *(volatile uint8_t  *)a; }

/* Compiler fence; the stock code also emits explicit I/O fences between the
 * paired MMIO writes, matched here with a full barrier. */
#define OM_FENCE() __asm__ __volatile__("fence" ::: "memory")

/* ---- hardware watchdog --------------------------------------------------- */
void om_wdt_kick(void)
{
    wr32(WDT_REG_OP, WDT_OP_CNT_CLR0);
    OM_FENCE();
    wr32(WDT_REG_OP, WDT_OP_CNT_CLR1);
    OM_FENCE();
}

void om_wdt_start_kicking(void)
{
    /* Bootloader already armed thresholds + enabled the counter; just make
     * sure it is enabled, then feed it. We do not reprogram thresholds so the
     * stock ~12 s reset window is preserved. */
    OM_FENCE();
    wr32(WDT_REG_OP, WDT_OP_WR_EN0);
    OM_FENCE();
    wr32(WDT_REG_OP, WDT_OP_WR_EN1);
    OM_FENCE();
    wr32(WDT_REG_CTL, rd32(WDT_REG_CTL) | WDT_CNT_EN);
    OM_FENCE();
    om_wdt_kick();
}

/* ---- RTC boot/DFU latch -------------------------------------------------- */
static void latch_write(uint8_t val)
{
    OM_FENCE();
    wr8(RTC_LATCH_LOCK, RTC_UNLOCK_MAGIC);   /* unlock */
    OM_FENCE();
    wr8(RTC_LATCH, val);                      /* write  */
    OM_FENCE();
    wr8(RTC_LATCH_LOCK, 0x00);                /* relock */
    OM_FENCE();
}

uint8_t om_boot_latch_read(void)
{
    uint8_t v = rd8(RTC_LATCH);
    OM_FENCE();
    return v;
}

static void boot_count_clear(void)
{
    uint8_t v = rd8(RTC_BOOT_VALUE);
    if (rd8(RTC_BOOT_MAGIC) != 0xB7u || rd8(RTC_BOOT_CHECK) != (uint8_t)(v ^ 0xEDu)) v = 0;
    v &= 0x04u;                               /* keep the other flag, zero the count */
    OM_FENCE();
    wr8(RTC_LATCH_LOCK, RTC_UNLOCK_MAGIC);
    OM_FENCE();
    wr8(RTC_BOOT_MAGIC, 0xB7u);
    OM_FENCE();
    wr8(RTC_BOOT_VALUE, v);
    OM_FENCE();
    wr8(RTC_BOOT_CHECK, (uint8_t)(v ^ 0xEDu));
    OM_FENCE();
    wr8(RTC_LATCH_LOCK, 0x00);
    OM_FENCE();
}

void om_boot_confirm(void)
{
    boot_count_clear();
    uint8_t v = om_boot_latch_read();
    /* clear DFU-request high nibble and the attempt counter (low nibble) */
    if (v & 0xF0u) {
        latch_write((uint8_t)(v & 0x0Fu));
        v = (uint8_t)(v & 0x0Fu);
    }
    if (v & 0x0Fu)
        latch_write((uint8_t)(v & 0xF0u));   /* zero the boot-attempt counter */
}

/* Reboot reason the bootloader treats as "stay in DFU". The stock SysEx handler
 * writes 5 (seg3 @0x40015dd6); 1 is an ordinary reboot and boots the app. */
#define OM_REASON_DFU   5u
#define WDT_CNT_PER_SEC 32000u

void om_enter_dfu(void)
{
    latch_write((uint8_t)((om_boot_latch_read() & 0x0Fu) | (OM_REASON_DFU << 4)));

    /* Reset in 1 s like stock. If the threshold write is refused, the
     * bootloader's 12 s watchdog still fires because we stop kicking here. */
    wr32(WDT_REG_OP, WDT_OP_WR_EN0);
    OM_FENCE();
    wr32(WDT_REG_OP, WDT_OP_WR_EN1);
    OM_FENCE();
    wr32(WDT_REG_RST_THD, WDT_CNT_PER_SEC);
    OM_FENCE();
    om_wdt_kick();
    wr32(WDT_REG_CTL, WDT_CNT_EN);
    for (;;)
        OM_FENCE();
}
