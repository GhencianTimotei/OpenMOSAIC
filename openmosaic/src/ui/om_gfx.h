/* Drawing for the 320x170 screen, RGB565 in memory. */
#ifndef OM_GFX_H
#define OM_GFX_H
#include <stdint.h>

#define RGB(r, g, b) (uint16_t)((((r) & 0xf8) << 8) | (((g) & 0xfc) << 3) | ((b) >> 3))

typedef struct { uint16_t at; uint8_t w, h; int8_t x, y; uint8_t step; } om_glyph_t;     /* 4 bits per pixel */
typedef struct { int cap; const om_glyph_t *g; const uint8_t *data; } om_font_t;         /* cap = height of a capital */
typedef struct { const char *id; int w, h; const uint16_t *pal; const uint8_t *px; } om_image_t;
extern const om_font_t om_f10, om_f13, om_f17, om_f26, om_f90;      /* f90: only #ABCDEFG */
extern const om_image_t om_faces[];                         /* modules, on the colour OM_FACE_BG; ends with id 0 */
#define OM_FACE_BG RGB(40, 40, 40)

void om_gfx_target(uint16_t *px, int stride);
uint16_t om_mix(uint16_t a, uint16_t b, int t);             /* 0 = a .. 256 = b */
void om_rect(int x, int y, int w, int h, uint16_t c);
void om_rrect(int x, int y, int w, int h, float r, uint16_t c);
void om_ring(int x, int y, int w, int h, float r, float line, uint16_t c);
void om_disc(float x, float y, float r, uint16_t c);
/* y is the top of the capitals. Returns the width; more than max is cut with "..". */
int  om_text(const om_font_t *f, int x, int y, const char *s, uint16_t c, int max);
int  om_text_w(const om_font_t *f, const char *s);
void om_text_r(const om_font_t *f, int right, int y, const char *s, uint16_t c);
void om_text_c(const om_font_t *f, int mid, int y, const char *s, uint16_t c, int max);
void om_image(const om_image_t *i, int x, int y, int dim);  /* dim 0..256: how far to the background */
void om_knob(int x, int y, int r, float norm, float from, uint16_t ring, uint16_t bg);
#endif
