/*
 * OpenMOSAIC: ST7789 panel of the Livtra MOSAIC, 320x240 landscape, 4-wire SPI.
 * Timing, init sequence and pins recovered from the stock firmware
 * (panel table entry "v3", the one its table selects).
 */
#include "panel_com.h"
#include "panel_dbi.h"

/* command, count of data, data...   (0x00, 1, n = wait n ms) */
static const u8 st7789_commands[] = {
    0x11, 0,
    0x00, 1, 0x78,
    0x36, 1, 0x60,
    0x2a, 4, 0x00, 0x00, 0x01, 0x3f,
    0x2b, 4, 0x00, 0x00, 0x00, 0xef,
    0x3a, 1, 0x05,
    0xb2, 5, 0x0c, 0x0c, 0x00, 0x33, 0x33,
    0xb7, 1, 0x75,
    0xbb, 1, 0x21,
    0xc0, 1, 0x2c,
    0xc2, 1, 0x01,
    0xc3, 1, 0x13,
    0xc4, 1, 0x20,
    0xc6, 1, 0x0f,
    0xd0, 2, 0xa4, 0xa1,
    0xd6, 1, 0xa1,
    0xe0, 14, 0x70, 0x04, 0x0a, 0x08, 0x07, 0x05, 0x32, 0x32, 0x48, 0x38, 0x15, 0x15, 0x2a, 0x2e,
    0xe1, 14, 0x70, 0x07, 0x0d, 0x09, 0x09, 0x16, 0x30, 0x44, 0x49, 0x39, 0x16, 0x16, 0x2b, 0x2f,
    0x21, 0,
    0x29, 0,
    0x00, 1, 0x14,
};

#define RESET_PIN "PD.23"
#define POWER_PIN "PD.18"       /* display supply switch, ACTIVE LOW */
static struct gpio_desc reset, power;

static int panel_prepare(void)
{
    long bl = hal_gpio_name2pin(AIC_PANEL_ENABLE_GPIO);

    /* backlight (active low) off until the first frame is on the panel */
    hal_gpio_set_func(GPIO_GROUP(bl), GPIO_GROUP_PIN(bl), 1);
    panel_backlight_disable(NULL, 0);
    hal_gpio_direction_output(GPIO_GROUP(bl), GPIO_GROUP_PIN(bl));

    /* supply on before reset and init, otherwise the panel misses both */
    panel_get_gpio(&power, POWER_PIN);
    hal_gpio_set_func(power.g, power.p, 1);
    panel_gpio_set_value(&power, 0);
    aic_delay_ms(20);

    panel_get_gpio(&reset, RESET_PIN);
    hal_gpio_set_func(reset.g, reset.p, 1);
    panel_gpio_set_value(&reset, 1);
    aic_delay_ms(1);
    panel_gpio_set_value(&reset, 0);
    aic_delay_ms(10);
    panel_gpio_set_value(&reset, 1);
    aic_delay_ms(50);
    return 0;
}

static int panel_unprepare(void)
{
    panel_gpio_set_value(&power, 1);
    return 0;
}

static struct aic_panel_funcs st7789_funcs = {
    .prepare = panel_prepare,
    .enable = panel_dbi_default_enable,
    .disable = panel_default_disable,
    .unprepare = panel_unprepare,
    .register_callback = panel_register_callback,
};

static struct display_timing st7789_timing = {
    .pixelclock   = 3600000,
    .hactive      = 320,
    .hfront_porch = 3,
    .hback_porch  = 2,
    .hsync_len    = 1,
    .vactive      = 240,
    .vfront_porch = 2,
    .vback_porch  = 3,
    .vsync_len    = 1,
};

static struct panel_dbi dbi = {
    .type = SPI,
    .format = SPI_4LINE_RGB565,
    .commands = {
        .buf = st7789_commands,
        .len = ARRAY_SIZE(st7789_commands),
    }
};

struct aic_panel dbi_st7789 = {
    .name = "panel-st7789",
    .timings = &st7789_timing,
    .funcs = &st7789_funcs,
    .dbi = &dbi,
    .connector_type = AIC_DBI_COM,
};
