/* Decides when the pedal should switch itself off. No hardware access. */
#ifndef OM_SHUTDOWN_H
#define OM_SHUTDOWN_H
#include <stdint.h>
#define OM_OFF_HOLD_MS   2000       /* power button, as in the stock firmware */
#define OM_OFF_EMPTY_MV  3500       /* = 0 % on the display                   */
#define OM_OFF_EMPTY_MS  20000      /* this long at 0 % switches off          */
typedef enum { OM_PWR_OK, OM_PWR_HOLDING, OM_PWR_LOW, OM_PWR_EMPTY, OM_PWR_OFF_KEY, OM_PWR_OFF_EMPTY } om_pwr_t;
/* Call often. key: power button pressed. mv: battery, 0 = unknown. ext: charger or
 * computer connected. HOLDING, LOW and EMPTY are reported once, for a message. */
om_pwr_t om_shutdown_step(uint32_t now_ms, int key, int mv, int ext);
#endif
