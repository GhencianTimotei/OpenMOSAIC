/* Phone audio on its way to the pedal: buffers it, follows the phone's clock
 * and converts 44.1 kHz to the pedal's 48 kHz. One thread pushes, one pulls. */
#ifndef OM_BT_STREAM_H
#define OM_BT_STREAM_H
#include <stdint.h>

#define OM_BTS_RING   16384             /* frames, 370 ms                         */
#define OM_BTS_TARGET 3528              /* frames kept waiting, 80 ms like stock  */

int  om_bts_init(void);                 /* 0 = ok; call before the others         */
void om_bts_push(const uint8_t *pcm, uint32_t bytes, int mono);      /* 16-bit    */
void om_bts_flush(void);                /* drop what is waiting                   */
int  om_bts_pull(float *l, float *r, int n);      /* n <= 64; 1 = there is sound  */

typedef struct { int playing, level, ppm; uint32_t frames, dropped, gaps; } om_bts_stats_t;
void om_bts_stats(om_bts_stats_t *s);
#endif
