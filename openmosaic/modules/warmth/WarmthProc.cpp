#ifndef WARMTH_H
#include "Warmth.h"
#endif
void Warmth::processReplacing(float **inputs, float **outputs, VstInt32 sampleFrames)
{
    float *in1 = inputs[0], *in2 = inputs[1], *out1 = outputs[0], *out2 = outputs[1];
    double drive = 1.0 + A * A * 15.0, iir = (0.02 + B * B * 0.9) * 44100.0 / getSampleRate();
    if (iir > 1.0) iir = 1.0;
    double volume = pow(10.0, (D * 40.0 - 20.0) / 20.0);
    if (gain < 0.0) gain = volume;
    while (--sampleFrames >= 0) {
        double l = *in1, r = *in2, dryL = l, dryR = r;
        l *= drive; r *= drive;
        if (l > 1.5707963) l = 1.5707963;
        if (l < -1.5707963) l = -1.5707963;
        if (r > 1.5707963) r = 1.5707963;
        if (r < -1.5707963) r = -1.5707963;
        l = l - l * l * l / 6.0 + l * l * l * l * l / 120.0;    /* sine shaper */
        r = r - r * r * r / 6.0 + r * r * r * r * r / 120.0;
        iirL += iir * (l - iirL); iirR += iir * (r - iirR);
        gain += 0.002 * (volume - gain);        /* no clicks while turning */
        *out1++ = (float)((dryL + (iirL - dryL) * C) * gain);
        *out2++ = (float)((dryR + (iirR - dryR) * C) * gain);
        in1++; in2++;
    }
}
