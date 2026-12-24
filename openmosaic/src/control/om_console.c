/*
 * A console device in front of the UART. Everything printed goes to both the
 * UART and a buffer for the USB serial port; typing works from either. The
 * buffer keeps the newest 8 KB while nobody listens, so the log of the start is
 * still there when the port is opened later.
 */
#include <rtthread.h>
#include <rthw.h>
#include <rtdevice.h>
#include "om_console.h"

#define OUT 8192                        /* powers of two */
#define IN  256
static char s_out[OUT], s_in[IN];
static volatile uint32_t s_ow, s_or, s_iw, s_ir;
static struct rt_device s_dev;
static rt_device_t s_uart;

uint32_t om_console_take(uint8_t *buf, uint32_t max)
{
    uint32_t n = 0;
    rt_base_t l = rt_hw_interrupt_disable();
    while (n < max && s_or != s_ow) buf[n++] = (uint8_t)s_out[s_or++ & (OUT - 1)];
    rt_hw_interrupt_enable(l);
    return n;
}
void om_console_input(const uint8_t *buf, uint32_t n)
{
    for (uint32_t i = 0; i < n && s_iw - s_ir < IN; i++) { s_in[s_iw & (IN - 1)] = (char)buf[i]; s_iw++; }
    if (n && s_dev.rx_indicate) s_dev.rx_indicate(&s_dev, n);
}

static rt_err_t uart_rx(rt_device_t d, rt_size_t n) { (void)d; return s_dev.rx_indicate ? s_dev.rx_indicate(&s_dev, n) : RT_EOK; }
static rt_err_t ok(rt_device_t d, rt_uint16_t f) { (void)d; (void)f; return RT_EOK; }
static rt_size_t rd(rt_device_t d, rt_off_t pos, void *b, rt_size_t n)
{
    rt_size_t k = 0;
    (void)d;
    while (k < n && s_ir != s_iw) { ((char *)b)[k++] = s_in[s_ir & (IN - 1)]; s_ir++; }
    return k ? k : rt_device_read(s_uart, pos, b, n);
}
static rt_size_t wr(rt_device_t d, rt_off_t pos, const void *b, rt_size_t n)
{
    const char *c = b;
    (void)d;
    rt_base_t l = rt_hw_interrupt_disable();
    for (rt_size_t i = 0; i < n; i++) {
        if (c[i] == '\n') s_out[s_ow++ & (OUT - 1)] = '\r';
        s_out[s_ow++ & (OUT - 1)] = c[i];
    }
    if (s_ow - s_or > OUT) s_or = s_ow - OUT;
    rt_hw_interrupt_enable(l);
    om_usb_serial_kick();
    return rt_device_write(s_uart, pos, b, n);
}

/* Runs before the shell's thread first gets the processor, so the shell picks
 * this device up by itself. If anything is missing, the plain UART stays. */
void om_console_start(void)
{
    s_uart = rt_console_get_device();
    if (!s_uart) return;
    s_dev.type = RT_Device_Class_Char;
    s_dev.open = ok; s_dev.read = rd; s_dev.write = wr;
    if (rt_device_register(&s_dev, "omcon", RT_DEVICE_FLAG_RDWR | RT_DEVICE_FLAG_INT_RX | RT_DEVICE_FLAG_STREAM)) return;
    if (rt_device_open(s_uart, RT_DEVICE_OFLAG_RDWR | RT_DEVICE_FLAG_INT_RX | RT_DEVICE_FLAG_STREAM)) return;
    rt_console_set_device("omcon");
    rt_device_set_rx_indicate(s_uart, uart_rx);
}
