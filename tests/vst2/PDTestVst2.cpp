// 브리지 VST2 검사용 아주 작은 신스 (FST 헤더로 빌드, GPL-3).
// 노트가 눌려 있는 동안 사인파를 낸다. --selftest가 브리지로 검사·로딩·렌더링을 확인한다.
#include <cmath>
#include <cstring>
#include <cstdint>
#include "pluginterfaces/vst2.x/aeffectx.h"

namespace
{
struct State
{
    AEffect effect {};
    float sampleRate = 44100.0f;
    double phase = 0.0;
    int held = 0;
    float gain = 0.5f;
};

State* stateOf (AEffect* e) { return static_cast<State*> (e->object); }

t_fstPtrInt dispatch (AEffect* e, int opcode, int index, t_fstPtrInt value, void* const ptr, float opt)
{
    auto* s = stateOf (e);
    (void) index; (void) value;
    switch (opcode)
    {
        case effClose:          delete s; return 0;
        case effSetSampleRate:  s->sampleRate = opt; return 0;
        case effGetPlugCategory: return kPlugCategSynth;
        case effGetEffectName:   std::strcpy (static_cast<char*> (ptr), "PDTestVst2"); return 1;
        case effGetProductString: std::strcpy (static_cast<char*> (ptr), "PDTestVst2"); return 1;
        case effGetVendorString: std::strcpy (static_cast<char*> (ptr), "PocketDAW"); return 1;
        case effGetVstVersion:   return 2400;
        case effProcessEvents:
        {
            auto* events = static_cast<VstEvents*> (ptr);
            for (int i = 0; events != nullptr && i < events->numEvents; ++i)
                if (events->events[i]->type == kVstMidiType)
                {
                    auto* m = reinterpret_cast<VstMidiEvent*> (events->events[i]);
                    const auto status = (unsigned char) m->midiData[0] & 0xf0;
                    const auto vel = (unsigned char) m->midiData[2];
                    if (status == 0x90 && vel > 0)
                        ++s->held;
                    else if (status == 0x80 || (status == 0x90 && vel == 0))
                        s->held = s->held > 0 ? s->held - 1 : 0;
                }
            return 1;
        }
        default: return 0;
    }
}

void processReplacing (AEffect* e, float** in, float** out, int frames)
{
    (void) in;
    auto* s = stateOf (e);
    const auto step = 2.0 * 3.14159265358979 * 440.0 / s->sampleRate;
    for (int i = 0; i < frames; ++i)
    {
        const auto v = s->held > 0 ? (float) std::sin (s->phase) * s->gain : 0.0f;
        s->phase += step;
        out[0][i] = v;
        out[1][i] = v;
    }
}

void process (AEffect* e, float** in, float** out, int frames) { processReplacing (e, in, out, frames); }
void setParameter (AEffect* e, int, float v) { stateOf (e)->gain = v; }
float getParameter (AEffect* e, int) { return stateOf (e)->gain; }
}

extern "C"
#if defined (_WIN32)
__declspec (dllexport)
#else
__attribute__ ((visibility ("default")))
#endif
AEffect* VSTPluginMain (audioMasterCallback)
{
    auto* s = new State();
    auto& e = s->effect;
    e.magic = kEffectMagic;
    e.dispatcher = dispatch;
    e.process = process;
    e.processReplacing = processReplacing;
    e.setParameter = setParameter;
    e.getParameter = getParameter;
    e.numPrograms = 1;
    e.numParams = 1;
    e.numInputs = 0;
    e.numOutputs = 2;
    e.flags = effFlagsCanReplacing | effFlagsIsSynth;
    e.object = s;
    e.uniqueID = 0x50445632; // 'PDV2'
    e.version = 1;
    return &e;
}
