/*
 * Nuvoton NAU88L21 codec (I2C2, address 0x1B) on I2S0, 48 kHz, 32-bit stereo.
 * Register values and order are the stock firmware's. The SoC supplies MCLK;
 * the codec makes the bit and frame clocks from it (codec = I2S master).
 */
#include <rtthread.h>
#include <rtdevice.h>
#include <string.h>
#include "aic_core.h"
#include "aic_hal_gpio.h"
#include "aic_hal_clk.h"
#include "aic_dma_id.h"
#include "hal_dma.h"
#include "hal_i2s.h"
#include "om_io.h"

#define ADDR      0x1B
#define GD        3
#define PIN_RESET 10            /* PD.10, low = reset            */
#define PIN_AMP   16            /* PD.16, low = output muted     */
#define PERIODS   4
#define WORDS     (OM_AUDIO_FRAMES * 2)
#define DMA_CH_SRC(c)  (*(volatile uint32_t *)((c)->base + 0x10))
#define DMA_CH_SINK(c) (*(volatile uint32_t *)((c)->base + 0x14))

static struct rt_i2c_bus_device *s_bus;
static aic_i2s_ctrl s_i2s;
static int32_t *s_rx, *s_tx;
static struct rt_semaphore s_sem;
uint16_t om_codec_id;
volatile uint32_t om_codec_late;

static int wr(uint8_t reg, uint16_t v)
{
    uint8_t b[4] = { 0, reg, v >> 8, v };
    struct rt_i2c_msg m = { .addr = ADDR, .flags = RT_I2C_WR, .len = 4, .buf = b };
    return rt_i2c_transfer(s_bus, &m, 1) == 1 ? 0 : -1;
}
static int rd(uint8_t reg, uint16_t *v)
{
    uint8_t a[2] = { 0, reg }, b[2] = { 0, 0 };
    struct rt_i2c_msg m[2] = { { .addr = ADDR, .flags = RT_I2C_WR, .len = 2, .buf = a },
                               { .addr = ADDR, .flags = RT_I2C_RD, .len = 2, .buf = b } };
    if (rt_i2c_transfer(s_bus, m, 2) != 2) return -1;
    *v = b[0] << 8 | b[1];
    return 0;
}
typedef struct { uint8_t r; uint16_t v; } rv_t;
static int table(const rv_t *t, int n)
{
    for (int i = 0; i < n; i++)
        if (wr(t[i].r, t[i].v)) { rt_kprintf("[openmosaic] codec: write %02x failed\n", t[i].r); return -1; }
    return 0;
}

static void rx_period(aic_i2s_ctrl *i2s, void *arg)
{
    (void)i2s;
    if ((uint32_t)(unsigned long)arg == I2S_RX_PERIOD_INT) rt_sem_release(&s_sem);
}

void om_codec_mute(int on)
{
    if (on) hal_gpio_clr_output(GD, PIN_AMP);
    if (s_bus) wr(0x31, on ? 0x2300 : 0x2000);
    if (!on) hal_gpio_set_output(GD, PIN_AMP);
}

int om_codec_start(void)
{
    static const rv_t init[] = {
        { 0x31, 0x2300 }, { 0x66, 0x0060 }, { 0x01, 0x0FFF }, { 0x03, 0x0050 }, { 0x1C, 0x000E }, { 0x1D, 0x2002 },
        { 0x72, 0x0170 }, { 0x73, 0x3308 }, { 0x76, 0x7140 }, { 0x34, 0xCFCF }, { 0x35, 0xCFCF }, { 0x4B, 0x2007 },
        { 0x6A, 0x1003 }, { 0x74, 0x0506 }, { 0x77, 0x0000 }, { 0x7E, 0x0101 }, { 0x7F, 0xC03F }, { 0x32, 0x0000 },
        { 0x80, 0x0320 }, { 0x0D, 0x0000 }, { 0x36, 0x0000 }, { 0x3A, 0x0000 }, { 0x30, 0x0000 },
    };
    i2s_format_t f = { .protocol = I2S_PROTOCOL_I2S, .polarity = I2S_LEFT_POLARITY_LOW, .rate = I2S_SAMPLE_RATE_48000,
                       .width = I2S_SAMPLE_WIDTH_32BIT, .slot_width = I2S_SAMPLE_WIDTH_32BIT, .channel = I2S_TDM_CHANNEL_2,
                       .sclk_nfs = 64, .mclk_nfs = 256 };
    uint16_t a = 0, b = 0;
    int i;

    s_bus = (struct rt_i2c_bus_device *)rt_device_find("i2c2");
    if (!s_bus) { rt_kprintf("[openmosaic] codec: no i2c2\n"); return -1; }

    hal_gpio_set_func(GD, PIN_AMP, 1); hal_gpio_clr_output(GD, PIN_AMP); hal_gpio_direction_output(GD, PIN_AMP);
    hal_gpio_set_func(GD, PIN_RESET, 1); hal_gpio_clr_output(GD, PIN_RESET); hal_gpio_direction_output(GD, PIN_RESET);
    rt_thread_mdelay(80);
    hal_gpio_set_output(GD, PIN_RESET);
    rt_thread_mdelay(80);

    for (i = 0; i < 50 && wr(0x00, 0xFFFF); i++) rt_thread_mdelay(2);
    if (i == 50) { rt_kprintf("[openmosaic] codec: no answer\n"); goto fail; }
    rt_thread_mdelay(10);
    if (table(init, sizeof init / sizeof init[0])) goto fail;

    /* SoC side: clocks first, the codec's clock generator locks to MCLK */
    hal_i2s_init(&s_i2s, 0);
    hal_clk_set_freq(CLK_AUDIO_SCLK, 24576000);
    f.stream = I2S_STREAM_PLAYBACK;
    if (hal_i2s_set_format(&s_i2s, &f)) goto fail;
    f.stream = I2S_STREAM_RECORD;
    if (hal_i2s_set_format(&s_i2s, &f)) goto fail;
    hal_i2s_slave_mode(&s_i2s);
    hal_i2s_mclk_out_enable(&s_i2s);
    hal_i2s_module_enable(&s_i2s);

    uint32_t clk = hal_clk_get_freq(s_i2s.clk_id);
    if (clk < 23996928 || clk > 24996928) { rt_kprintf("[openmosaic] codec: bad clock %d\n", (int)clk); goto fail; }
    /* integer.fraction multiplier, 24 fraction bits: 768 kHz * 2^32 / clock */
    uint32_t m = (uint32_t)((((uint64_t)768000 << 32) + clk / 2) / clk);
    const rv_t fll[] = {
        { 0x03, 0x0053 }, { 0x04, 0x1801 }, { 0x0A, m >> 16 & 0xff }, { 0x0B, m & 0xffff }, { 0x06, m >> 24 },
        { 0x07, 0x8010 }, { 0x08, 0xC000 }, { 0x09, 0x6940 }, { 0x1E, 0x2000 },
    };
    if (table(fll, sizeof fll / sizeof fll[0])) goto fail;
    rt_thread_mdelay(10);
    if (wr(0x03, 0x8053) || wr(0x1D, 0x200A) || rd(0x03, &a) || rd(0x1D, &b) || rd(0x58, &om_codec_id)) goto fail;
    if (a != 0x8053 || b != 0x200A) { rt_kprintf("[openmosaic] codec: read back %04x %04x\n", a, b); goto fail; }

    s_rx = aicos_malloc_align(MEM_DEFAULT, PERIODS * WORDS * 4, 64);
    s_tx = aicos_malloc_align(MEM_DEFAULT, PERIODS * WORDS * 4, 64);
    if (!s_rx || !s_tx) goto fail;
    memset(s_rx, 0, PERIODS * WORDS * 4); memset(s_tx, 0, PERIODS * WORDS * 4);
    rt_sem_init(&s_sem, "om_aud", 0, RT_IPC_FLAG_FIFO);
    hal_i2s_attach_callback(&s_i2s, rx_period, RT_NULL);
    s_i2s.tx_info.buf_info.buf = s_tx; s_i2s.rx_info.buf_info.buf = s_rx;
    s_i2s.tx_info.buf_info.buf_len = s_i2s.rx_info.buf_info.buf_len = PERIODS * WORDS * 4;
    s_i2s.tx_info.buf_info.period_len = s_i2s.rx_info.buf_info.period_len = WORDS * 4;
    hal_i2s_playback_start(&s_i2s, &f);
    hal_i2s_record_start(&s_i2s, &f);
    if (!s_i2s.tx_info.dma_chan || !s_i2s.rx_info.dma_chan) goto fail;
    if (rt_sem_take(&s_sem, 100)) { rt_kprintf("[openmosaic] codec: no samples arriving\n"); goto fail; }
    rt_kprintf("[openmosaic] codec id %04x, clock %d Hz, running\n", om_codec_id, (int)clk);
    return 0;
fail:
    hal_gpio_clr_output(GD, PIN_AMP);
    rt_kprintf("[openmosaic] codec: start failed\n");
    return -1;
}

int om_codec_wait(void)
{
    if (rt_sem_take(&s_sem, 50)) return -1;
    while (!rt_sem_trytake(&s_sem)) om_codec_late++;    /* fell behind: take the newest block */
    return 0;
}

/* The DMA position registers say where the hardware is, so a late block never
 * shifts the buffers against each other. */
void om_codec_block(int32_t **in, int32_t **out)
{
    uint32_t r = (DMA_CH_SINK(s_i2s.rx_info.dma_chan) - (uint32_t)s_rx) / (WORDS * 4);
    uint32_t t = (DMA_CH_SRC(s_i2s.tx_info.dma_chan) - (uint32_t)s_tx) / (WORDS * 4);
    *in = s_rx + ((r + PERIODS - 1) % PERIODS) * WORDS;
    *out = s_tx + ((t + 2) % PERIODS) * WORDS;
    aicos_dcache_invalid_range((unsigned long *)*in, WORDS * 4);
}
void om_codec_done(int32_t *out) { aicos_dcache_clean_range((unsigned long *)out, WORDS * 4); }
