/* Tuner: the audio thread feeds it, the screen thread reads the pitch. */
#ifndef OM_TUNER_H
#define OM_TUNER_H
#include <stdint.h>
extern volatile uint8_t om_tuner_on;        /* also mutes the output jack */
void  om_tuner_feed(const float *l, const float *r, uint32_t n);    /* 48 kHz */
float om_tuner_pitch(void);                 /* Hz, 0 = nothing clear to hear */
/* Nearest note (MIDI number) for A4 = 440 Hz; cents -50..50. */
int   om_tuner_note(float hz, float *cents);
#endif
