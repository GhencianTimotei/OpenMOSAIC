/* The shell and the log, on the UART and on the USB serial port. */
#ifndef OM_CONSOLE_H
#define OM_CONSOLE_H
#include <stdint.h>
void     om_console_start(void);                        /* first thing in main */
/* for the USB side; any context */
uint32_t om_console_take(uint8_t *buf, uint32_t max);   /* output waiting for the computer */
void     om_console_input(const uint8_t *buf, uint32_t n);
void     om_usb_serial_kick(void);                      /* implemented by the USB side: output is waiting */
#endif
