/* Battery: ADC channel 4 behind a 1:2 divider. 3.5 V = 0 %, 4.2 V = 100 %, as
 * in the stock firmware. PC.2 tells whether external power is connected. */
#include <rtthread.h>
#include <rtdevice.h>
#include "aic_core.h"
#include "hal_adcim.h"
#include "om_io.h"
#include "om_watchdog.h"

int om_battery_mv(void)
{
    static rt_adc_device_t s_adc;
    int v;
    if (!s_adc) {
        s_adc = (rt_adc_device_t)rt_device_find("gpai");
        if (!s_adc || rt_adc_enable(s_adc, 4)) { s_adc = RT_NULL; return 0; }
    }
    v = (int)rt_adc_read(s_adc, 4);
    return v > 0 ? (hal_adcim_auto_calibration(v, 3.0f, 10000) * 2 + 5) / 10 : 0;
}
int om_power_external(void)
{
    static rt_base_t pin = -2;
    if (pin == -2 && (pin = rt_pin_get("PC.2")) >= 0) rt_pin_mode(pin, PIN_MODE_INPUT);
    return pin >= 0 && rt_pin_read(pin) == PIN_HIGH;
}
int om_power_button(void)
{
    static rt_base_t pin = -2;
    if (pin == -2 && (pin = rt_pin_get("PB.4")) >= 0) rt_pin_mode(pin, PIN_MODE_INPUT);
    return pin >= 0 && rt_pin_read(pin) == PIN_HIGH;
}
/* The bootloader sets PA.5 high, which keeps the supply on after the button is
 * let go. */
void om_power_release(void)
{
    rt_base_t pin = rt_pin_get("PA.5");
    rt_pin_write(pin, PIN_LOW);
    rt_pin_mode(pin, PIN_MODE_OUTPUT);
}
/* Why we started. Taken this early because the SDK clears both later on:
 * reset flags (bit 0 = power came up, higher bits = watchdog and others) and the
 * reason a restart left behind. */
static uint32_t s_flags, s_reason;
static int read_cause(void)
{
    s_flags = *(volatile uint32_t *)0x1900f000u;
    s_reason = om_boot_latch_read() >> 4;
    return 0;
}
INIT_BOARD_EXPORT(read_cause);

/* Same rule as stock. A restart, a crash or an update never ends up here, so a
 * fault in the charging screen itself leads to a normal start. */
int om_power_plugged_in(void)
{
    int key = 0, ext = om_power_external();
    for (int i = 0; i < 10; i++) { key |= om_power_button(); rt_thread_mdelay(5); }
    rt_kprintf("[openmosaic] start cause: flags %x reason %d charger %d button %d\n", s_flags, s_reason, ext, key);
#ifdef OM_TEST_CHARGE
    if (s_reason == 1) s_flags = s_reason = 0;
#endif
    return !(s_flags & ~1u) && !s_reason && ext && !key;
}
/* Call about once a second. Percent, or -1 if unknown. */
int om_battery_percent(void)
{
    static int avg, shown = -1;
    int v = om_battery_mv(), p;
    if (v < 1000) return shown;
    avg = avg ? avg + (v * 16 - avg) / 8 : v * 16;          /* loud notes pull the voltage down */
    p = (avg / 16 - 3500) / 7;
    p = p < 0 ? 0 : p > 100 ? 100 : p;
    if (shown < 0 || p > shown + 1 || p < shown - 1 || p == 0 || p == 100) shown = p;
    return shown;
}
