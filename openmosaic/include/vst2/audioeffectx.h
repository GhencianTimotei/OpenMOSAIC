/*
 * Enough of the VST 2 C++ plugin API to compile the *source* of simple effects
 * and instruments for the pedal. Written for OpenMOSAIC from the publicly known
 * interface; contains no Steinberg code. No editors, no plugin binaries.
 */
#ifndef OM_AUDIOEFFECTX_H
#define OM_AUDIOEFFECTX_H
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "om_module.h"

typedef int16_t  VstInt16;
typedef int32_t  VstInt32;
typedef int64_t  VstInt64;
typedef intptr_t VstIntPtr;
struct AEffect { VstInt32 magic, flags, numPrograms, numParams, numInputs, numOutputs, initialDelay, uniqueID, version; void *object; };
typedef VstIntPtr (*audioMasterCallback)(AEffect *, VstInt32, VstInt32, VstIntPtr, void *, float);

enum { kVstMaxProgNameLen = 24, kVstMaxParamStrLen = 8, kVstMaxVendorStrLen = 64, kVstMaxProductStrLen = 64, kVstMaxEffectNameLen = 32 };
enum { kVstVersion = 2400 };
enum VstPlugCategory { kPlugCategUnknown = 0, kPlugCategEffect, kPlugCategSynth, kPlugCategAnalysis, kPlugCategMastering, kPlugCategSpacializer, kPlugCategRoomFx, kPlugSurroundFx, kPlugCategRestoration, kPlugCategOfflineProcess, kPlugCategShell, kPlugCategGenerator };
enum VstEventTypes { kVstMidiType = 1, kVstSysExType = 6 };
struct VstEvent { VstInt32 type, byteSize, deltaFrames, flags; char data[16]; };
struct VstMidiEvent { VstInt32 type, byteSize, deltaFrames, flags, noteLength, noteOffset; char midiData[4]; char detune, noteOffVelocity, reserved1, reserved2; };
struct VstEvents { VstInt32 numEvents; VstIntPtr reserved; VstEvent *events[2]; };
enum VstTimeInfoFlags { kVstTransportPlaying = 1 << 1, kVstPpqPosValid = 1 << 9, kVstTempoValid = 1 << 10, kVstTimeSigValid = 1 << 13 };
struct VstTimeInfo { double samplePos, sampleRate, nanoSeconds, ppqPos, tempo, barStartPos, cycleStartPos, cycleEndPos; VstInt32 timeSigNumerator, timeSigDenominator, smpteOffset, smpteFrameRate, samplesToNextClock, flags; };

inline char *vst_strncpy(char *d, const char *s, size_t n) { strncpy(d, s, n); d[n] = 0; return d; }
inline char *vst_strncat(char *d, const char *s, size_t n) { strncat(d, s, n); d[n] = 0; return d; }
#ifndef CCONST
#define CCONST(a, b, c, d) ((((VstInt32)(a)) << 24) | (((VstInt32)(b)) << 16) | (((VstInt32)(c)) << 8) | ((VstInt32)(d)))
#endif

class AudioEffect {
public:
    AudioEffect(audioMasterCallback, VstInt32 programs, VstInt32 params)
    { memset(&cEffect, 0, sizeof cEffect); cEffect.numPrograms = programs; cEffect.numParams = params; cEffect.numInputs = cEffect.numOutputs = 2; cEffect.object = this; }
    virtual ~AudioEffect() {}
    AEffect *getAeffect() { return &cEffect; }

    virtual void setParameter(VstInt32, float) {}
    virtual float getParameter(VstInt32) { return 0; }
    virtual void setParameterAutomated(VstInt32 i, float v) { setParameter(i, v); }
    virtual void processReplacing(float **in, float **out, VstInt32 n) = 0;
    virtual void processDoubleReplacing(double **, double **, VstInt32) {}
    virtual void open() {}
    virtual void close() {}
    virtual void suspend() {}
    virtual void resume() {}
    virtual void setSampleRate(float v) { sampleRate = v; }
    virtual void setBlockSize(VstInt32 v) { blockSize = v; }
    virtual float getSampleRate() { return sampleRate; }
    virtual VstInt32 getBlockSize() { return blockSize; }
    virtual void setProgram(VstInt32 p) { curProgram = p; }
    virtual VstInt32 getProgram() { return curProgram; }
    virtual void setProgramName(char *) {}
    virtual void getProgramName(char *t) { *t = 0; }
    virtual void getParameterLabel(VstInt32, char *t) { *t = 0; }
    virtual void getParameterDisplay(VstInt32, char *t) { *t = 0; }
    virtual void getParameterName(VstInt32, char *t) { *t = 0; }
    virtual VstInt32 getChunk(void **, bool = false) { return 0; }
    virtual VstInt32 setChunk(void *, VstInt32, bool = false) { return 0; }

    virtual void setNumInputs(VstInt32 n) { cEffect.numInputs = n; }
    virtual void setNumOutputs(VstInt32 n) { cEffect.numOutputs = n; }
    virtual void setUniqueID(VstInt32 id) { cEffect.uniqueID = id; }
    virtual void setInitialDelay(VstInt32 d) { cEffect.initialDelay = d; }
    virtual void canProcessReplacing(bool = true) {}
    virtual void canDoubleReplacing(bool = true) {}
    virtual void programsAreChunks(bool = true) {}

    /* the pedal's printf has no %f */
    virtual void float2string(float v, char *t, VstInt32 n)
    {
        char b[24]; float a = fabsf(v); int neg = v < 0;
        if (!(a < 1e8f)) { snprintf(t, (size_t)n, "%s", "inf"); return; }
        long d = a < 100 ? 1000 : a < 1000 ? 10 : 1, q = (long)((double)a * d + 0.5);
        if (d == 1) snprintf(b, sizeof b, "%s%ld", neg && q ? "-" : "", q);
        else snprintf(b, sizeof b, d == 10 ? "%s%ld.%01ld" : "%s%ld.%03ld", neg && q ? "-" : "", q / d, q % d);
        snprintf(t, (size_t)n, "%s", b);
    }
    virtual void int2string(VstInt32 v, char *t, VstInt32 n) { snprintf(t, (size_t)n, "%ld", (long)v); }
    virtual void dB2string(float v, char *t, VstInt32 n) { if (v <= 0) snprintf(t, (size_t)n, "-oo"); else float2string(20.0f * log10f(v), t, n); }
    virtual void Hz2string(float s, char *t, VstInt32 n) { float2string(s != 0 ? sampleRate / s : 0, t, n); }
    virtual void ms2string(float s, char *t, VstInt32 n) { float2string(s * 1000.0f / sampleRate, t, n); }

    const om_host_t *omHost = nullptr;      /* set by the adapter */
protected:
    float sampleRate = 48000.0f;
    VstInt32 blockSize = OM_BLOCK_MAX, numPrograms = 0, numParams = 0, curProgram = 0;
    AEffect cEffect;
    audioMasterCallback audioMaster = nullptr;
};

class AudioEffectX : public AudioEffect {
public:
    using AudioEffect::AudioEffect;
    virtual VstInt32 canDo(char *) { return 0; }
    virtual VstInt32 processEvents(VstEvents *) { return 0; }
    virtual bool getEffectName(char *) { return false; }
    virtual bool getVendorString(char *) { return false; }
    virtual bool getProductString(char *) { return false; }
    virtual VstInt32 getVendorVersion() { return 0; }
    virtual VstPlugCategory getPlugCategory() { return kPlugCategEffect; }
    virtual void isSynth(bool = true) {}
    virtual void wantEvents(VstInt32 = 1) {}
    virtual void noTail(bool = true) {}
    virtual bool setBypass(bool) { return false; }
    virtual bool updateDisplay() { return false; }
    virtual VstInt32 getVstVersion() { return kVstVersion; }
    virtual VstInt32 startProcess() { return 0; }
    virtual VstInt32 stopProcess() { return 0; }
    virtual VstTimeInfo *getTimeInfo(VstInt32)
    {
        memset(&omTime, 0, sizeof omTime);
        omTime.sampleRate = sampleRate; omTime.tempo = omHost ? omHost->tempo_bpm() : 120.0;
        omTime.timeSigNumerator = omTime.timeSigDenominator = 4;
        omTime.flags = kVstTempoValid | kVstTimeSigValid;
        return &omTime;
    }
private:
    VstTimeInfo omTime;
};
#endif
