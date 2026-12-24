#include "om_shutdown.h"

om_pwr_t om_shutdown_step(uint32_t now, int key, int mv, int ext)
{
    static uint32_t t_key, t_empty, t_mv;
    static int armed, down, told, low, empty, avg;

    /* The button must be seen released first: it is still down from switching on. */
    if (!key) { armed = 1; down = told = 0; }
    else if (armed) {
        if (!down) { down = 1; t_key = now; }
        if (now - t_key >= OM_OFF_HOLD_MS) { armed = 0; return OM_PWR_OFF_KEY; }
        if (!told && now - t_key >= 500) { told = 1; return OM_PWR_HOLDING; }
    }

    if (ext || mv < 1000) { low = empty = avg = 0; return OM_PWR_OK; }     /* on power, or no reading */
    if (!avg) { avg = mv * 16; t_mv = now; }
    else if (now - t_mv >= 250) { t_mv = now; avg += (mv * 16 - avg) / 16; }   /* about 4 s */
    if (avg > OM_OFF_EMPTY_MV * 16) empty = 0;
    else if (!empty) { empty = 1; t_empty = now; return OM_PWR_EMPTY; }
    else if (now - t_empty >= OM_OFF_EMPTY_MS) { empty = 0; return OM_PWR_OFF_EMPTY; }
    if (!low && avg < (OM_OFF_EMPTY_MV + 70) * 16) { low = 1; return OM_PWR_LOW; }      /* 10 % */
    return OM_PWR_OK;
}
