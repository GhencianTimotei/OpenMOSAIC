/*
 * Log-structured store: records are appended to 4 KB sectors; the newest valid
 * one of each key counts. One sector is always kept blank to clean up into.
 */
#include <string.h>
#include "om_flash.h"
#include "om_store.h"

#define MAGIC 0x31504d4fu       /* "OMP1" */
#define NS    ((int)OM_STORE_SECTORS)
typedef struct { uint32_t magic; uint16_t key, len; uint32_t seq, crc; } hdr_t;
typedef struct { uint32_t addr, seq; uint16_t len; uint8_t used; } ent_t;

static ent_t s_e[OM_STORE_KEYS];
static uint32_t s_seq, s_writes;
static int s_cur = -1, s_ok;            /* sector being filled                 */
static uint32_t s_pos;
static uint8_t s_blank[NS];
static uint32_t s_buf[(OM_STORE_MAX + sizeof(hdr_t)) / 4], s_chk[sizeof s_buf / 4];

static uint32_t crc32(uint32_t c, const void *d, unsigned n)
{
    const uint8_t *p = d;
    c = ~c;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1)); }
    return ~c;
}
static uint32_t sum(const hdr_t *h, const void *data)
{
    return crc32(crc32(0, &h->key, 8), data, h->len);       /* key, len, seq + data */
}
static uint32_t at(int sec) { return OM_STORE_BASE + (uint32_t)sec * OM_FLASH_SECTOR; }
static uint32_t span(uint32_t len) { return (uint32_t)sizeof(hdr_t) + ((len + 15u) & ~15u); }

static int is_blank(uint32_t a, uint32_t n)
{
    while (n) {
        uint32_t k = n < sizeof s_chk ? n : (uint32_t)sizeof s_chk;
        if (om_flash_read(a, s_chk, k)) return 0;
        for (uint32_t i = 0; i < k / 4; i++) if (s_chk[i] != ~0u) return 0;
        a += k; n -= k;
    }
    return 1;
}
/* Reads the record at a into s_buf: 1 good, 0 damaged but skippable, -1 end. */
static int rec(uint32_t a, uint32_t end, hdr_t *h)
{
    if (a + sizeof *h > end || om_flash_read(a, h, sizeof *h) || h->magic != MAGIC ||
        h->len > OM_STORE_MAX || a + span(h->len) > end) return -1;
    if (h->key >= OM_STORE_KEYS || (h->len && om_flash_read(a + sizeof *h, s_buf, h->len))) return 0;
    return sum(h, s_buf) == h->crc;
}
static int erase(int sec)
{
    s_blank[sec] = !om_flash_erase(at(sec)) && is_blank(at(sec), OM_FLASH_SECTOR);
    return s_blank[sec] ? 0 : -1;
}
static int blanks(void) { int n = 0; for (int i = 0; i < NS; i++) n += s_blank[i]; return n; }
static unsigned live(int sec)
{
    unsigned n = 0;
    for (int k = 0; k < OM_STORE_KEYS; k++)
        if (s_e[k].used && (s_e[k].addr - OM_STORE_BASE) / OM_FLASH_SECTOR == (unsigned)sec) n += span(s_e[k].len);
    return n;
}
/* s_buf holds hdr + data */
static int append(const hdr_t *h)
{
    uint32_t a = at(s_cur) + s_pos, n = span(h->len);
    if (s_cur < 0 || s_pos + n > OM_FLASH_SECTOR) return -1;
    s_pos += n; s_writes++;
    if (om_flash_write(a, s_buf, n) || om_flash_read(a, s_chk, n) || memcmp(s_buf, s_chk, n)) {
        s_pos = OM_FLASH_SECTOR;            /* do not trust this sector further */
        return -1;
    }
    s_e[h->key] = (ent_t){ a, h->seq, h->len, 1 };
    return 0;
}
/* Start a blank sector; if it was the last one, empty another into it. */
static int open_next(void)
{
    int v = -1; unsigned best = ~0u;
    int from = s_cur < 0 ? 0 : s_cur, i;
    for (i = 0; i < NS && !blanks(); i++)       /* an erase failed earlier: try again */
        if (!live(i)) erase(i);
    for (i = 1; i <= NS && !s_blank[(from + i) % NS]; i++) ;
    if (i > NS) return -1;
    s_cur = (from + i) % NS; s_pos = 0; s_blank[s_cur] = 0;
    if (blanks()) return 0;
    for (i = 1; i < NS; i++) {
        int k = (s_cur + i) % NS;
        unsigned l = live(k);
        if (l < best) { best = l; v = k; }
    }
    if (best > OM_FLASH_SECTOR) return -1;
    for (int k = 0; k < OM_STORE_KEYS; k++) {
        ent_t *e = &s_e[k];
        if (!e->used || (e->addr - OM_STORE_BASE) / OM_FLASH_SECTOR != (unsigned)v) continue;
        if (om_flash_read(e->addr, s_buf, span(e->len))) return -1;
        hdr_t h; memcpy(&h, s_buf, sizeof h);
        if (append(&h)) return -1;
    }
    return erase(v);
}

int om_store_mount(void)
{
    uint32_t fill[NS];
    memset(s_e, 0, sizeof s_e); s_seq = 0; s_cur = -1; s_pos = OM_FLASH_SECTOR; s_ok = 0;
    for (int i = 0; i < NS; i++) {
        uint32_t a = at(i), end = a + OM_FLASH_SECTOR; hdr_t h; int r;
        if (om_flash_read(a, &h, sizeof h)) return -1;
        s_blank[i] = is_blank(a, OM_FLASH_SECTOR);
        while (!s_blank[i] && (r = rec(a, end, &h)) >= 0) {
            if (r) {
                ent_t *e = &s_e[h.key];
                if (!e->used || (int32_t)(h.seq - e->seq) > 0) *e = (ent_t){ a, h.seq, h.len, 1 };
                if ((int32_t)(h.seq - s_seq) > 0) { s_seq = h.seq; s_cur = i; }
            }
            a += span(h.len);
        }
        fill[i] = a - at(i);
    }
    if (s_cur >= 0 && is_blank(at(s_cur) + fill[s_cur], OM_FLASH_SECTOR - fill[s_cur])) s_pos = fill[s_cur];
    if (!blanks()) {                    /* power went during a clean-up: drop a sector that is not needed */
        int i, cur = s_cur;
        for (i = 0; i < NS && live(i); i++) ;
        if (i == NS) {                  /* half-copied sector: its records are all still elsewhere */
            for (i = 0; i < NS; i++) {
                uint32_t a = at(i), end = a + OM_FLASH_SECTOR; hdr_t h; int r, only = 0;
                while ((r = rec(a, end, &h)) >= 0) {
                    if (r && s_e[h.key].used && s_e[h.key].addr == a) {
                        int copy = 0;
                        for (int j = 0; j < NS && !copy; j++) {
                            uint32_t b = at(j), be = b + OM_FLASH_SECTOR; hdr_t g; int q;
                            if (j == i) continue;
                            while ((q = rec(b, be, &g)) >= 0) {
                                if (q && g.key == h.key && g.seq == h.seq) { s_e[h.key].addr = b; copy = 1; break; }
                                b += span(g.len);
                            }
                        }
                        if (!copy) { only = 1; break; }
                    }
                    a += span(h.len);
                }
                if (!only) break;
            }
        }
        if (i < NS) { erase(i); if (i == cur) { s_cur = -1; s_pos = OM_FLASH_SECTOR; } }
    }
    s_ok = 1;
    return 0;
}

int om_store_get(unsigned key, void *buf, unsigned max)
{
    if (!s_ok || key >= OM_STORE_KEYS || !s_e[key].used || !s_e[key].len || s_e[key].len > max) return 0;
    return om_flash_read(s_e[key].addr + sizeof(hdr_t), buf, s_e[key].len) ? 0 : s_e[key].len;
}

int om_store_put(unsigned key, const void *buf, unsigned len)
{
    if (!s_ok || key >= OM_STORE_KEYS || len > OM_STORE_MAX) return -1;
    if (!len && (!s_e[key].used || !s_e[key].len)) return 0;
    for (int t = 0; t < 2 * NS; t++) {
        if (s_cur < 0 || s_pos + span(len) > OM_FLASH_SECTOR) {
            if (open_next() && !blanks()) return -1;
            if (s_pos + span(len) > OM_FLASH_SECTOR) continue;
        }
        hdr_t h = { MAGIC, (uint16_t)key, (uint16_t)len, s_seq + 1, 0 };
        memset(s_buf, 0xff, sizeof s_buf);
        h.crc = sum(&h, buf);
        memcpy(s_buf, &h, sizeof h);
        if (len) memcpy((uint8_t *)s_buf + sizeof h, buf, len);
        s_seq++;
        if (!append(&h)) return 0;
    }
    return -1;
}

void om_store_info(unsigned *used, unsigned *blank, unsigned *writes)
{
    unsigned n = 0;
    for (int i = 0; i < NS; i++) n += live(i);
    *used = n; *blank = (unsigned)blanks(); *writes = s_writes;
}
