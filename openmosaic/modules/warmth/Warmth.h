/* Example written the way open-source VST 2 plugins are: nothing here knows
 * about the pedal. Tape-like saturation, computed in double precision. */
#ifndef WARMTH_H
#define WARMTH_H
#include "audioeffectx.h"
#include <set>
#include <string>
enum { kParamA = 0, kParamB = 1, kParamC = 2, kParamD = 3, kNumParameters = 4 };
const int kNumPrograms = 0;
const int kNumInputs = 2;
const int kNumOutputs = 2;
const unsigned long kUniqueId = 'wrmt';
class Warmth : public AudioEffectX {
public:
    Warmth(audioMasterCallback audioMaster);
    ~Warmth();
    virtual bool getEffectName(char *name);
    virtual VstPlugCategory getPlugCategory();
    virtual void processReplacing(float **inputs, float **outputs, VstInt32 sampleFrames);
    virtual float getParameter(VstInt32 index);
    virtual void setParameter(VstInt32 index, float value);
    virtual void getParameterLabel(VstInt32 index, char *text);
    virtual void getParameterName(VstInt32 index, char *text);
    virtual void getParameterDisplay(VstInt32 index, char *text);
    virtual VstInt32 canDo(char *text);
private:
    std::set<std::string> _canDo;
    double iirL, iirR, gain;             /* gain: smoothed volume */
    float A, B, C, D;
};
#endif
