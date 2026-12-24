/* Captures of amps and pedals made with Neural Amp Modeler (.nam files): OM_NAM_USER
 * places for the player's own, one flash sector each. Only one kind of network is
 * small enough: "A2 Lite", which every A2 file contains besides the full one. It has
 * 23 layers of 3 channels and OM_NAM_WEIGHTS weights. The app takes them out of the
 * file and sends them as they are; here they become 16 bit integers, each group with
 * a power of two that fits what really happens inside this network. */
#ifndef OM_NAM_H
#define OM_NAM_H
#include <stdint.h>
#define OM_NAM_LAYERS  23
#define OM_NAM_WEIGHTS 1871
#define OM_NAM_CONV    1404                 /* of them in the long filters */
#define OM_NAM_USER    8
#define OM_NAM_NAME    16
#define OM_NAM_CHUNK   11                   /* weights in one message */
#define OM_NAM_PIECES  ((OM_NAM_WEIGHTS + OM_NAM_CHUNK - 1) / OM_NAM_CHUNK)

/* "Q n" = integer / 2^n. Filter i takes the residual (Q x) without its middle (mid, Q midq)
 * as 16 bit in Q hist[i][signal] and gives 32 bit in Q conv[i], so its weights are in the
 * difference. The other weights are in the Q given for their group. */
typedef struct {
    uint32_t magic, crc;
    char     name[OM_NAM_NAME];
    float    gain;                          /* makes it about as loud as the input */
    float    first[3], head_bias, scale;
    int8_t   x, skip, head, midq;
    int8_t   hist[OM_NAM_LAYERS][3], mid[OM_NAM_LAYERS][3], conv[OM_NAM_LAYERS], bias[OM_NAM_LAYERS], mix[OM_NAM_LAYERS], out[OM_NAM_LAYERS], outb[OM_NAM_LAYERS];
    int8_t   pad[1];
    /* per layer: [to][from][tap, oldest first], bias 3, input 3, out [to][from], out bias 3; then the head [from][tap] */
    int16_t  w[OM_NAM_CONV + OM_NAM_LAYERS * 18 + 48];
    uint8_t  rest[4096 - 308 - 2 * (OM_NAM_CONV + OM_NAM_LAYERS * 18 + 48)];
} om_nam_t;

static inline int om_nam_taps(int layer) { return layer == 14 || layer == 15 ? 15 : 6; }
static inline int om_nam_step(int layer)
{
    static const uint8_t d[7] = { 1, 3, 7, 17, 41, 101, 239 };
    return layer == 14 ? 1 : layer == 15 ? 13 : d[(layer < 14 ? layer : layer - 16) % 7];
}

/* any thread, also audio */
const char *om_nam_name(int i);             /* 0 = empty place */
const om_nam_t *om_nam_get(int i);          /* 0 = empty */
uint32_t om_nam_version(int i);             /* changes with the content */

/* control thread */
void om_nam_mount(void);                    /* reads them from flash; before the chain is loaded */
int  om_nam_begin(void);                    /* a new one is coming, in any order of its pieces; -1 = not now */
int  om_nam_chunk(unsigned k, const float *w);
int  om_nam_commit(int i, const char *name);    /* 0 = begun, then call om_nam_work() until it is done; errors as there */
int  om_nam_work(unsigned ms);              /* goes on for about that long; 1 = not done yet, 0 = saved, -1 = flash or memory, -2 = pieces missing or unusable */
int  om_nam_erase(int i);
#endif
