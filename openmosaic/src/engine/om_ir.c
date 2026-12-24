/* The library of impulse responses, see om_ir.h. */
#include <math.h>
#include <string.h>
#include "om_engine.h"
#include "om_flash.h"
#include "om_ir.h"

#define MAGIC 0x31524d4fu                   /* "OMR1" */
typedef struct { uint32_t magic, crc; char name[OM_IR_NAME]; float gain; uint8_t rest[36]; int16_t s[OM_IR_LEN]; } rec_t;
typedef char fits[sizeof(rec_t) == OM_FLASH_SECTOR ? 1 : -1];

static rec_t s_new;                         /* being received */
static uint8_t s_have[OM_IR_LEN / OM_IR_CHUNK];
static rec_t *s_user;                       /* copy in the big memory: the audio thread cannot wait for flash */
static float s_gain[OM_IR_BUILTIN];
static volatile uint32_t s_ver[OM_IR_N];
static uint32_t s_count;

static uint32_t crc32(const void *d, unsigned n)
{
    const uint8_t *p = d; uint32_t c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1)); }
    return ~c;
}
static uint32_t sum(const rec_t *r) { return crc32(r->name, sizeof *r - 8); }
static uint32_t at(int user) { return OM_IR_BASE + (uint32_t)user * OM_FLASH_SECTOR; }

/* Loudness: mean power gain from 60 Hz to 3 kHz, every octave counting the same
 * but the upper ones falling off as the overtones of a string do. */
static float loud(const int16_t *s, unsigned n)
{
    float sum = 0, w = 0;
    for (int i = 0; i < 34; i++) {
        float hz = 60 * powf(2, (float)i / 6), a = 2 * 3.14159265f * hz / 48000, c = cosf(a), d = sinf(a), x = 1, y = 0, re = 0, im = 0;
        float k = hz < 250 ? 1 : 250 / hz;
        for (unsigned j = 0; j < n; j++) { re += (float)s[j] * x; im -= (float)s[j] * y; float t = x * c - y * d; y = x * d + y * c; x = t; }
        sum += k * (re * re + im * im); w += k;
    }
    return sqrtf(sum / w);
}

void om_ir_mount(void)
{
    for (int i = 0; i < OM_IR_BUILTIN; i++) { s_gain[i] = 1 / loud(om_irs[i].s, om_irs[i].n); s_ver[i] = 1; }
    if (!s_user) s_user = om_port_alloc(OM_IR_USER * sizeof *s_user, OM_MEM_BIG);
    if (!s_user) return;
    for (int i = 0; i < OM_IR_USER; i++) {
        rec_t *r = &s_user[i];
        if (om_flash_read(at(i), r, sizeof *r) || r->magic != MAGIC || r->crc != sum(r) || !(r->gain > 0 && r->gain < 1)) memset(r, 0, sizeof *r);
        r->name[OM_IR_NAME - 1] = 0;
        s_ver[OM_IR_BUILTIN + i] = ++s_count;
    }
}
const char *om_ir_name(int i)
{
    if (i < 0 || i >= OM_IR_N) return 0;
    if (i < OM_IR_BUILTIN) return om_irs[i].name;
    i -= OM_IR_BUILTIN;
    return s_user && s_user[i].magic ? s_user[i].name : 0;
}
const int16_t *om_ir_data(int i, unsigned *n, float *gain)
{
    if (!om_ir_name(i)) return 0;
    if (i < OM_IR_BUILTIN) { *n = om_irs[i].n; *gain = s_gain[i]; return om_irs[i].s; }
    *n = OM_IR_LEN; *gain = s_user[i - OM_IR_BUILTIN].gain;
    return s_user[i - OM_IR_BUILTIN].s;
}
uint32_t om_ir_version(int i) { return i >= 0 && i < OM_IR_N ? s_ver[i] : 0; }

void om_ir_begin(void) { memset(&s_new, 0, sizeof s_new); memset(s_have, 0, sizeof s_have); }
int om_ir_chunk(unsigned k, const int16_t *s)
{
    if (k >= sizeof s_have) return -1;
    memcpy(s_new.s + k * OM_IR_CHUNK, s, OM_IR_CHUNK * sizeof *s); s_have[k] = 1;
    return 0;
}
static void changed(int user) { s_ver[OM_IR_BUILTIN + user] = ++s_count; }
int om_ir_commit(int user, const char *name)
{
    if (user < 0 || user >= OM_IR_USER || !s_user) return -1;
    for (unsigned k = 0; k < sizeof s_have; k++) if (!s_have[k]) return -2;
    float l = loud(s_new.s, OM_IR_LEN);
    if (!(l > 100)) return -2;
    s_new.gain = 1 / l;
    memset(s_new.name, 0, sizeof s_new.name); strncpy(s_new.name, name[0] ? name : "IR", OM_IR_NAME - 1);
    memset(s_new.rest, 0xff, sizeof s_new.rest);
    s_new.crc = sum(&s_new); s_new.magic = MAGIC;
    /* the first word goes last: without it the sector counts as empty */
    rec_t *r = &s_user[user];
    if (om_flash_erase(at(user)) || om_flash_write(at(user) + 256, (uint8_t *)&s_new + 256, sizeof s_new - 256) ||
        om_flash_write(at(user), &s_new, 256)) { memset(r, 0, sizeof *r); changed(user); return -1; }
    memset(r, 0, 4);
    if (om_flash_read(at(user), r, sizeof *r) || memcmp(r, &s_new, sizeof *r)) { memset(r, 0, sizeof *r); changed(user); return -1; }
    changed(user);
    return 0;
}
int om_ir_erase(int user)
{
    if (user < 0 || user >= OM_IR_USER || !s_user || !s_user[user].magic) return -1;
    if (om_flash_erase(at(user))) return -1;
    memset(&s_user[user], 0, sizeof *s_user); changed(user);
    return 0;
}
