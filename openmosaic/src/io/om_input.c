/*
 * Two push encoders and three footswitches, sampled every millisecond.
 * Pins recovered from the stock firmware; all are active low with pull-ups.
 *   MASTER:   A=PE.9  B=PE.10 push=PE.11     footswitches A, B, C: PE.1 PE.2 PB.9
 *   SELECTOR: A=PB.5  B=PB.6  push=PB.7
 */
#include <rtthread.h>
#include <rthw.h>
#include "aic_core.h"
#include "aic_hal_gpio.h"
#include "om_io.h"

#define GPIO_IN(g) (*(volatile uint32_t *)(0x18700000u + (g) * 0x100u))
enum { GB = 1, GE = 4 };
#define DEBOUNCE_MS 6
#define HOLD_MS     600

static om_input_ev_t s_q[64];
static volatile uint32_t s_w, s_r;
static struct rt_timer s_timer;

void om_input_inject(om_input_ev_t ev)
{
    rt_base_t l = rt_hw_interrupt_disable();
    if (s_w - s_r < 64) { s_q[s_w & 63] = ev; s_w++; }
    rt_hw_interrupt_enable(l);
}
int om_input_get(om_input_ev_t *ev)
{
    if (s_r == s_w) return 0;
    *ev = s_q[s_r & 63]; s_r++;
    return 1;
}
/* bit 0-4 keys, bit 5/6 encoder 1 A/B, bit 7/8 encoder 2 A/B; 1 = contact closed */
unsigned om_input_raw(void)
{
    uint32_t b = ~GPIO_IN(GB), e = ~GPIO_IN(GE);
    return (e >> 11 & 1) | (b >> 7 & 1) << 1 | (e >> 1 & 1) << 2 | (e >> 2 & 1) << 3 | (b >> 9 & 1) << 4 |
           (e >> 9 & 1) << 5 | (e >> 10 & 1) << 6 | (b >> 5 & 1) << 7 | (b >> 6 & 1) << 8;
}

static void poll(void *arg)
{
    /* transitions of (A,B) as pin levels; stock counts +1 for A rising while B is low */
    static const int8_t STEP[16] = { 0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0 };
    static uint8_t enc[2] = { 3, 3 }, cnt[OM_N_KEYS], down[OM_N_KEYS], held[OM_N_KEYS];
    static int8_t acc[2];
    static uint16_t ms[OM_N_KEYS];
    unsigned raw = om_input_raw();
    (void)arg;
    for (int i = 0; i < 2; i++) {
        unsigned c = raw >> (5 + 2 * i), a = !(c & 1), b = !(c >> 1 & 1), now = a << 1 | b;
        if (now == enc[i]) continue;
        acc[i] += STEP[enc[i] << 2 | now];
        if (now == 3) {                         /* back at the detent */
            if (acc[i] >= 2 || acc[i] <= -2)
                om_input_inject((om_input_ev_t){ i ? OM_EV_SELECT : OM_EV_MASTER, 0, acc[i] > 0 ? 1 : -1 });
            acc[i] = 0;
        }
        enc[i] = now;
    }
    for (int k = 0; k < OM_N_KEYS; k++) {
        unsigned on = raw >> k & 1;
        if (on != down[k]) {
            if (++cnt[k] >= DEBOUNCE_MS) {
                down[k] = on; cnt[k] = 0;
                if (on) { ms[k] = 0; held[k] = 0; om_input_inject((om_input_ev_t){ OM_EV_DOWN, k, 0 }); }
                else {
                    if (!held[k]) om_input_inject((om_input_ev_t){ OM_EV_CLICK, k, 0 });
                    om_input_inject((om_input_ev_t){ OM_EV_UP, k, 0 });
                }
            }
        } else cnt[k] = 0;
        if (down[k] && !held[k] && ++ms[k] >= HOLD_MS) { held[k] = 1; om_input_inject((om_input_ev_t){ OM_EV_HOLD, k, 0 }); }
    }
}

void om_input_start(void)
{
    static const uint8_t pin[][2] = { { GE, 9 }, { GE, 10 }, { GE, 11 }, { GB, 5 }, { GB, 6 }, { GB, 7 }, { GE, 1 }, { GE, 2 }, { GB, 9 } };
    for (unsigned i = 0; i < sizeof pin / sizeof pin[0]; i++) {
        hal_gpio_set_func(pin[i][0], pin[i][1], 1);
        hal_gpio_direction_input(pin[i][0], pin[i][1]);
        hal_gpio_set_bias_pull(pin[i][0], pin[i][1], PIN_PULL_UP);
    }
    rt_timer_init(&s_timer, "om_in", poll, RT_NULL, 1, RT_TIMER_FLAG_PERIODIC | RT_TIMER_FLAG_HARD_TIMER);
    rt_timer_start(&s_timer);
    rt_kprintf("[openmosaic] controls ready\n");
}
