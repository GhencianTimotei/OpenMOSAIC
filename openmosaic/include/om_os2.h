/* 2x oversampling for clippers: 15-tap half-band filter up and down. */
#ifndef OM_OS2_H
#define OM_OS2_H
#include <stdint.h>
typedef struct { float u[8], d[16]; uint32_t ui, di; } om_os2_t;
/* odd taps of the half band; the centre tap is 0.5 */
#define OM_HB0 0.30396f
#define OM_HB1 (-0.07239f)
#define OM_HB2 0.02318f
#define OM_HB3 (-0.00475f)
static inline void om_os2_up(om_os2_t *o, float x, float y[2])
{
    float *z = o->u; uint32_t i = ++o->ui;
    z[i & 7] = x;
#define Z(k) z[(i - (k)) & 7]
    y[0] = 2.0f * (OM_HB0 * (Z(3) + Z(4)) + OM_HB1 * (Z(2) + Z(5)) + OM_HB2 * (Z(1) + Z(6)) + OM_HB3 * (Z(0) + Z(7)));
    y[1] = Z(3);
#undef Z
}
static inline float om_os2_down(om_os2_t *o, const float x[2])
{
    float *z = o->d; uint32_t i = o->di += 2;
    z[(i - 1) & 15] = x[0]; z[i & 15] = x[1];
#define Z(k) z[(i - (k)) & 15]
    return 0.5f * Z(7) + OM_HB0 * (Z(6) + Z(8)) + OM_HB1 * (Z(4) + Z(10)) + OM_HB2 * (Z(2) + Z(12)) + OM_HB3 * (Z(0) + Z(14));
#undef Z
}
#endif
