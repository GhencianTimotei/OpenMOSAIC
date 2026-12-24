/* What the engine needs from the operating system. */
#include <rtthread.h>
#include <rthw.h>
#include <string.h>
#include "aic_core.h"
#include "om_engine.h"

/* Header in front of each block remembers the heap; 32 bytes keep alignment. */
void *om_port_alloc(size_t n, om_mem_t where)
{
    int type = where == OM_MEM_BIG ? MEM_CMA : MEM_DEFAULT;
    uint8_t *p = RT_NULL;
    if (type == MEM_DEFAULT) {
        /* keep some fast memory for USB, threads and the screen */
        rt_uint32_t total = 0, used = 0, max = 0;
        rt_memory_info(&total, &used, &max);
        if (total - used > n + 96 * 1024) p = aicos_malloc(MEM_DEFAULT, n + 32);
        if (!p) type = MEM_CMA;
    }
    if (!p) p = aicos_malloc(type, n + 32);
    if (!p) return RT_NULL;
    memset(p, 0, n + 32);
    *(int *)p = type;
    return p + 32;
}
void om_port_free(void *p)
{
    if (p) { uint8_t *b = (uint8_t *)p - 32; aicos_free(*(int *)b, b); }
}
unsigned long om_port_lock(void) { return rt_hw_interrupt_disable(); }
void om_port_unlock(unsigned long s) { rt_hw_interrupt_enable(s); }
void om_port_sleep_ms(int ms) { rt_thread_mdelay(ms); }
uint32_t om_port_us(void) { return (uint32_t)aic_get_time_us(); }
