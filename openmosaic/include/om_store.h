/* Small records in flash, addressed by a key. A new version is always written
 * next to the old one, so losing power never damages what was saved before. */
#ifndef OM_STORE_H
#define OM_STORE_H
#include <stdint.h>
#define OM_STORE_KEYS 27
#define OM_STORE_MAX  1344          /* bytes in one record */
int  om_store_mount(void);                                  /* 0 = usable      */
int  om_store_get(unsigned key, void *buf, unsigned max);   /* length, 0 = none */
int  om_store_put(unsigned key, const void *buf, unsigned len);  /* 0 = saved; len 0 deletes */
void om_store_info(unsigned *used_bytes, unsigned *blank_sectors, unsigned *writes);
#endif
