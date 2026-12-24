/*
 * The three colour LEDs above A, B and C (WS2812 type) on PB.8, as in the stock
 * firmware: SPI controller 2 at 3 MHz sends 4 bits for each LED bit, 1100 = 1 and
 * 1000 = 0. The chain starts at C. Colours go out as green, red, blue.
 *
 * Everything fits into the SPI's 64 byte FIFO, so other threads cannot tear the
 * signal apart by interrupting this one.
 */
#include <rtthread.h>
#include <string.h>
#include "aic_core.h"
#include "aic_hal_gpio.h"
#include "aic_clk_id.h"
#include "hal_qspi.h"
#include "om_io.h"

#define LEAD  8
#define TOTAL 64            /* the rest after 36 data bytes is the reset pause */
static qspi_master_handle s_spi;
static struct rt_mutex s_lock;
static int s_ready;         /* 1 = running, -1 = failed */
static int led_lock_init(void) { rt_mutex_init(&s_lock, "om_led", RT_IPC_FLAG_PRIO); return 0; }
INIT_PREV_EXPORT(led_lock_init);

static int start(void)
{
    struct qspi_master_config cfg = { .idx = 2, .clk_in_hz = 72000000, .clk_id = CLK_QSPI2, .cs_polarity = HAL_QSPI_CS_POL_VALID_LOW };
    hal_gpio_set_func(1, 8, 3);
    hal_gpio_set_bias_pull(1, 8, 0);
    hal_gpio_set_drive_strength(1, 8, 3);
    if (hal_qspi_master_init(&s_spi, &cfg)) return -1;
    hal_qspi_master_set_bus_freq(&s_spi, 3000000);
    hal_qspi_master_set_bus_width(&s_spi, HAL_QSPI_BUS_WIDTH_SINGLE);
    return 1;
}
int om_leds_show(const uint8_t rgb[3][3])
{
    static uint8_t b[TOTAL] __attribute__((aligned(64)));
    static const uint8_t order[3] = { 1, 0, 2 };
    uint8_t *p = b + LEAD;
    int e = -1;
    rt_mutex_take(&s_lock, RT_WAITING_FOREVER);
    if (!s_ready) s_ready = start();
    if (s_ready > 0) {
        memset(b, 0, sizeof b);
        for (int led = 2; led >= 0; led--) for (int c = 0; c < 3; c++)
            for (int k = 6; k >= 0; k -= 2) {
                unsigned v = rgb[led][order[c]] >> k;
                *p++ = (uint8_t)((v & 2 ? 0xc0 : 0x80) | (v & 1 ? 0x0c : 0x08));
            }
        struct qspi_transfer t = { .tx_data = b, .data_len = TOTAL };
        e = hal_qspi_master_transfer_sync(&s_spi, &t);
    }
    rt_mutex_release(&s_lock);
    return e;
}
void om_leds_off(void)
{
    static const uint8_t none[3][3];
    om_leds_show(none);
}
