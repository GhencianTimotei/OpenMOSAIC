#include <rtthread.h>
#include <rtdevice.h>
#include "spi_flash.h"
#include "spi_flash_sfud.h"
#include <stdlib.h>
#include "aic_core.h"
#include "om_flash.h"

static sfud_flash *dev(void)
{
    static sfud_flash *s;
    if (!s) s = (sfud_flash *)rt_sfud_flash_find_by_dev_name("norflash0");
    return s;
}

/* The driver uses DMA: everything goes through one cache-aligned buffer. */
static uint8_t s_bounce[OM_FLASH_SECTOR] __attribute__((aligned(64)));
static struct rt_mutex s_lock;
static int lock_init(void) { rt_mutex_init(&s_lock, "om_fl", RT_IPC_FLAG_PRIO); return 0; }
INIT_PREV_EXPORT(lock_init);

int om_flash_read(uint32_t addr, void *buf, uint32_t len)
{
    sfud_flash *f = dev();
    int e = 0;
    if (!f || !f->init_ok) return -1;
    rt_mutex_take(&s_lock, RT_WAITING_FOREVER);
    while (len && !e) {
        uint32_t n = len < sizeof s_bounce ? len : sizeof s_bounce;
        e = (int)sfud_read(f, addr, n, s_bounce);
        rt_memcpy(buf, s_bounce, n);
        addr += n; buf = (uint8_t *)buf + n; len -= n;
    }
    rt_mutex_release(&s_lock);
    return e;
}

static int ours(uint32_t addr, uint32_t len)
{
    return addr >= OM_IR_BASE && len <= OM_FLASH_SECTOR &&       /* impulse responses, captures, presets */
           addr + len <= OM_STORE_BASE + OM_STORE_SECTORS * OM_FLASH_SECTOR;
}
int om_flash_write(uint32_t addr, const void *buf, uint32_t len)
{
    sfud_flash *f = dev();
    int e;
    if (!f || !f->init_ok || !ours(addr, len)) return -1;
    rt_mutex_take(&s_lock, RT_WAITING_FOREVER);
    rt_memcpy(s_bounce, buf, len);
    e = (int)sfud_write(f, addr, len, s_bounce);
    rt_mutex_release(&s_lock);
    return e;
}
int om_flash_erase(uint32_t addr)
{
    sfud_flash *f = dev();
    int e;
    if (!f || !f->init_ok || !ours(addr, OM_FLASH_SECTOR) || addr % OM_FLASH_SECTOR ||
        f->chip.erase_gran != OM_FLASH_SECTOR) return -1;
    rt_mutex_take(&s_lock, RT_WAITING_FOREVER);
    e = (int)sfud_erase(f, addr, OM_FLASH_SECTOR);
    rt_mutex_release(&s_lock);
    return e;
}

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1)); }
    return ~c;
}
/* fdump <first sector> <count>: base64 lines for tools on the computer */
static void fdump(int argc, char **argv)
{
    static const char B[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint32_t a = argc > 1 ? strtoul(argv[1], 0, 0) : 0, n = argc > 2 ? strtoul(argv[2], 0, 0) : 1;
    uint8_t *b = aicos_malloc(MEM_CMA, OM_FLASH_SECTOR + 64);
    rt_device_t con = rt_console_get_device();
    if (!b) return;
    for (; n--; a++) {
        char t[80]; uint32_t i, blank = 1;
        rt_memset(b, 0, OM_FLASH_SECTOR + 64);
        if (om_flash_read(a * OM_FLASH_SECTOR, b, OM_FLASH_SECTOR)) { rt_kprintf("@E %d\n", a); break; }
        for (i = 0; i < OM_FLASH_SECTOR; i++) if (b[i] != 0xff) blank = 0;
        rt_kprintf("@S %d %08x %d\n", a, crc32(b, OM_FLASH_SECTOR), blank);
        if (blank) continue;
        for (i = 0; i < OM_FLASH_SECTOR; i += 57) {
            int k = 0;
            for (uint32_t j = i; j < i + 57 && j < OM_FLASH_SECTOR; j += 3) {
                uint32_t v = b[j] << 16 | b[j + 1] << 8 | b[j + 2];
                t[k++] = B[v >> 18]; t[k++] = B[v >> 12 & 63]; t[k++] = B[v >> 6 & 63]; t[k++] = B[v & 63];
            }
            t[k++] = '\r'; t[k++] = '\n';
            rt_device_write(con, 0, t, k);
        }
    }
    rt_kprintf("@D\n");
    aicos_free(MEM_CMA, b);
}
MSH_CMD_EXPORT(fdump, dump flash sectors as base64: fdump first count);
