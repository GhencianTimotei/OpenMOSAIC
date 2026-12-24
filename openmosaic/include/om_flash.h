/* The 2 MB SPI flash chip. Map (from the stock firmware):
 *   spl 0x000000, env 0x026000, os 0x028000, presets 0x0FC000 (Livtra's),
 *   ui_asset 0x1A8000 (Livtra's), device_info 0x1FF000.
 * Everything Livtra stores is encrypted. We write only to the end of the "os"
 * area, which neither our image nor the stock one reaches; writes and erases
 * anywhere else are refused. Firmware images must stay below 0xB8000 bytes.
 * Going back to the stock firmware overwrites impulse responses and captures. */
#ifndef OM_FLASH_H
#define OM_FLASH_H
#include <stdint.h>
#define OM_FLASH_SECTOR 4096u
#define OM_STORE_BASE   0x0F0000u
#define OM_STORE_SECTORS 12u
#define OM_IR_BASE      0x0E0000u           /* the player's impulse responses, om_ir.h */
#define OM_IR_SECTORS   8u
#define OM_NAM_BASE     0x0E8000u           /* the player's captures, om_nam.h */
#define OM_NAM_SECTORS  8u
int om_flash_read(uint32_t addr, void *buf, uint32_t len);          /* 0 = ok */
int om_flash_write(uint32_t addr, const void *buf, uint32_t len);   /* erased area only */
int om_flash_erase(uint32_t addr);                                  /* one sector */
#endif
