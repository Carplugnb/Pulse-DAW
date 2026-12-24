#include "BuiltIns.h"
#include "../Edition.h"
#include "orchestra/OrchestraProcessor.h"
#include "drums/PulseDrums.h"
#include "sounds/PulseSounds.h"
#include "voice/PulseVoice.h"
#include "wave/PresetImport.h"
#include "wave/PulseWave.h"
#include "reverb/PulseReverb.h"
#include "tune/PulseTune.h"
#include "loudness/PulseLoudness.h"
#include "master/PulseMaster.h"
#include "mix/PulseComp.h"
#include "mix/PulseDelay.h"
#include "mix/PulseDrive.h"
#include "mix/PulseEq.h"
#include "mix/PulseMotion.h"
#include "mix/PulseShape.h"

// 헤더를 섞지 않으려고 생성·연결 함수만 선언해서 쓴다.
#if PULSE_GPL_PARTS
juce::AudioProcessor* JUCE_CALLTYPE pocketdaw_createDexed(); // third_party/dexed (GPLv3)

namespace pocketdaw_vial // third_party/vital/pocketdaw/VialAdapter.cpp (GPLv3)
{
std::unique_ptr<juce::AudioProcessor> create();
juce::StringArray programNames (juce::AudioProcessor&);
int currentProgram (juce::AudioProcessor&);
void loadProgram (juce::AudioProcessor&, int);
bool loadPresetFile (juce::AudioProcessor&, const juce::File&, juce::String&);
}

namespace pocketdaw_dexed // third_party/dexed/pocketdaw/DexedAdapter.cpp (GPLv3)
{
bool loadPresetFile (juce::AudioProcessor&, const juce::File&, juce::String&);
}

namespace pocketdaw_obxf // third_party/obxf/pocketdaw/ObxfAdapter.cpp (GPLv3)
{
    bool loadPresetFile (juce::AudioProcessor&, const juce::File&, juce::String&);
    std::unique_ptr<juce::AudioProcessor> create();
    juce::StringArray programNames (juce::AudioProcessor&);
    int currentProgram (juce::AudioProcessor&);
    void loadProgram (juce::AudioProcessor&, int);
}
#endif

// mda 플러그인들 (MIT, Paul Kellett · JUCE 이식 M.I. Hollemans): third_party/mda/pocketdaw/Mda*.cpp
juce::AudioProcessor* pocketdaw_mda_create_EPiano(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Piano(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_JX10(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_DX10(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Ambience(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Delay(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Detune(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_RingMod(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Stereo(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Image(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Dynamics(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Limiter(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Overdrive(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Bandisto(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Degrade(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_RezFilter(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_SubSynth(); // third_party/mda (MIT)
juce::AudioProcessor* pocketdaw_mda_create_Dither(); // third_party/mda (MIT)

namespace pocketdaw_nam // third_party/nam/pocketdaw/NamAdapter.cpp (MIT)
{
std::unique_ptr<juce::AudioProcessor> create();
bool loadPresetFile (juce::AudioProcessor&, const juce::File&, juce::String&);
}

#if PULSE_GPL_PARTS
// Dragonfly 리버브 (GPLv3): third_party/dragonfly/pocketdaw/Dragonfly*.cpp
juce::AudioProcessor* pocketdaw_create_dragonfly_hall();
juce::AudioProcessor* pocketdaw_create_dragonfly_room();
juce::AudioProcessor* pocketdaw_create_dragonfly_plate();
juce::AudioProcessor* pocketdaw_create_dragonfly_early();
#endif

#if JUCE_INTEL
 #include <immintrin.h>
#endif

namespace pd
{

namespace
{
    /** 우리가 만든 것의 라이선스: 공개판은 앱과 같은 GPLv3, 소스를 닫은 판은 앱의 사용 조건 */
    constexpr const char* ourLicence = edition::gplParts ? "GPLv3" : "Pulse";

    /** mda 플러그인 하나 (자체 프로그램은 JUCE 프로그램 그대로, 화면은 파라미터 보기). */
    BuiltInPlugin mda (const char* id, const char* name, const char* description, bool instrument,
                       juce::AudioProcessor* (*create)(), const char* category = "")
    {
        BuiltInPlugin p;
        p.id = id;
        p.name = name;
        p.description = juce::String::fromUTF8 (description);
        p.manufacturer = "mda (Paul Kellett)";
        p.licence = "MIT";
        p.isInstrument = instrument;
        p.numOutputs = 2;
        p.create = [create] { return std::unique_ptr<juce::AudioProcessor> (create()); };
        p.category = juce::String::fromUTF8 (category);
        return p;
    }
}

const std::vector<BuiltInPlugin>& builtInPlugins()
{
    static const std::vector<BuiltInPlugin> list = []
    {
        std::vector<BuiltInPlugin> l {
        // 순정 소리: 녹음한 악기 · 합성기 · 톤휠 오르간 (목록은 resources/sounds/patches.json)
        { "sounds", "Pulse Sounds", juce::String::fromUTF8 ("피아노 · 기타 · 베이스 · 현악 · 관악 · 신스 ") + juce::String (sounds::PatchBank::get().patches().size()) + juce::String::fromUTF8 ("가지"),
          "Semanti Labs", ourLicence, true, 2,
          [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<sounds::PulseSoundsProcessor>()); }, {}, {}, {} },
        // 웨이브테이블 신스 (프리셋은 resources/sounds/wave.json)
        { "pulse-wave", "Pulse Wave", juce::String::fromUTF8 ("웨이브테이블 신스 · 비틀기 · FM · 필터 둘 · 프리셋 ") + juce::String (wave::factoryPresets().size()) + juce::String::fromUTF8 ("개"),
          "Semanti Labs", ourLicence, true, 2,
          [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<wave::PulseWaveProcessor>()); }, {}, {}, {},
          { "vital" }, wave::loadVitalFile },
        // 노래하는 악기: 음마다 적은 가사를 부른다. 목소리는 로봇 하나만 들어 있고, 나머지는 사용자가 가져온다.
        { "pulse-voice", "Pulse Voice", juce::String::fromUTF8 ("가사를 적으면 불러요 · 가나 · 로마자 · 한글 · UTAU 형식의 목소리"), "Semanti Labs", ourLicence, true, 2,
          [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<voice::PulseVoiceProcessor>()); }, {}, {}, {} },
       #if PULSE_GPL_PARTS
        { "dexed", "Dexed", juce::String::fromUTF8 ("DX7 FM 신스 · 프리셋 32개"), "Digital Suburban", "GPLv3", true, 2,
          [] { return std::unique_ptr<juce::AudioProcessor> (pocketdaw_createDexed()); }, {}, {}, {},
          { "syx" }, pocketdaw_dexed::loadPresetFile },
        { "obxf", "OB-Xf", juce::String::fromUTF8 ("OB-X 계열 아날로그 신스 · 공장 패치 600여 개"), "Surge Synth Team", "GPLv3", true, 2,
          [] { return pocketdaw_obxf::create(); },
          pocketdaw_obxf::programNames, pocketdaw_obxf::currentProgram, pocketdaw_obxf::loadProgram,
          { "fxp" }, pocketdaw_obxf::loadPresetFile },
        // id는 "vial" 그대로 (저장된 프로젝트가 이 id로 악기를 찾는다). 보이는 이름만 VitaRM.
        { "vial", "VitaRM", juce::String::fromUTF8 ("스펙트럼 웨이브테이블 신스 · arm64 네이티브 · 기본 프리셋 6개"), "Semanti Labs", "GPLv3", true, 2,
          [] { return pocketdaw_vial::create(); },
          pocketdaw_vial::programNames, pocketdaw_vial::currentProgram, pocketdaw_vial::loadProgram,
          { "vital" }, pocketdaw_vial::loadPresetFile },
       #endif
        // SFZ 오케스트라 라이브러리(VSCO 2 CE · VPO)를 sfizz(BSD-2)로 연주. 라이브러리는 앱에 넣지 않고 받거나 가져온다.
        { "orchestra", "Pulse Orchestra", juce::String::fromUTF8 ("현악·관악 오케스트라 (VSCO 2 CE · VPO) · 노트마다 주법"), "Semanti Labs",
          edition::gplParts ? "GPLv3 (sfizz BSD-2)" : "sfizz BSD-2", true, 2,
          [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<orchestra::OrchestraProcessor>()); }, {}, {}, {} },
        // 녹음한 드럼 킷 · 전자 킷. C1부터 16음이 드럼 패드 16개와 맞는다.
        { "drums", "Pulse Drums", juce::String::fromUTF8 ("진짜 드럼 킷 3가지 · 전자 킷 4가지 · 타악기 27가지 · 방 울림"), "Semanti Labs", ourLicence, true, 2,
          [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<drums::PulseDrumsProcessor>()); }, {}, {}, {} },
        };
        l.push_back (mda ("mda-epiano", "mda EPiano", "로즈 계열 일렉트릭 피아노 · 프리셋 8개", true, pocketdaw_mda_create_EPiano));
        l.push_back (mda ("mda-piano", "mda Piano", "샘플 기반 어쿠스틱 피아노 (가벼움) · 프리셋 8개", true, pocketdaw_mda_create_Piano));
        l.push_back (mda ("mda-jx10", "mda JX10", "2오실레이터 아날로그 폴리 신스 · 프리셋 52개", true, pocketdaw_mda_create_JX10));
        l.push_back (mda ("mda-dx10", "mda DX10", "가벼운 2오퍼레이터 FM 신스 · 프리셋 32개", true, pocketdaw_mda_create_DX10));
        l.push_back (mda ("mda-ambience", "mda Ambience", "짧은 공간감 리버브", false, pocketdaw_mda_create_Ambience, "공간"));
        l.push_back (mda ("mda-delay", "mda Delay", "스테레오 딜레이 (좌우 시간 따로, 피드백 톤)", false, pocketdaw_mda_create_Delay, "공간"));
        l.push_back (mda ("mda-detune", "mda Detune", "살짝 음을 어긋나게 해 두껍게 (코러스 대신)", false, pocketdaw_mda_create_Detune, "모듈레이션"));
        l.push_back (mda ("mda-ringmod", "mda RingMod", "링 모듈레이터 (금속성 소리)", false, pocketdaw_mda_create_RingMod, "모듈레이션"));
        l.push_back (mda ("mda-stereo", "mda Stereo", "모노를 스테레오로 넓히기", false, pocketdaw_mda_create_Stereo, "모듈레이션"));
        l.push_back (mda ("mda-image", "mda Image", "미드·사이드 폭과 위치 조절", false, pocketdaw_mda_create_Image, "모듈레이션"));
        l.push_back (mda ("mda-dynamics", "mda Dynamics", "컴프레서 + 리미터 + 게이트", false, pocketdaw_mda_create_Dynamics, "다이내믹"));
        l.push_back (mda ("mda-limiter", "mda Limiter", "간단한 피크 리미터", false, pocketdaw_mda_create_Limiter, "다이내믹"));
        l.push_back (mda ("mda-overdrive", "mda Overdrive", "부드러운 오버드라이브", false, pocketdaw_mda_create_Overdrive, "드라이브"));
        l.push_back (mda ("mda-bandisto", "mda Bandisto", "3밴드 디스토션", false, pocketdaw_mda_create_Bandisto, "드라이브"));
        l.push_back (mda ("mda-degrade", "mda Degrade", "비트·샘플레이트 낮추기 (로파이)", false, pocketdaw_mda_create_Degrade, "드라이브"));
        l.push_back (mda ("mda-rezfilter", "mda RezFilter", "레조넌스 필터 + 엔벨로프·LFO", false, pocketdaw_mda_create_RezFilter, "EQ·필터"));
        l.push_back (mda ("mda-subsynth", "mda SubSynth", "서브 베이스 더하기", false, pocketdaw_mda_create_SubSynth, "기타"));
        l.push_back (mda ("mda-dither", "mda Dither", "비트 줄일 때 디더 (마스터링)", false, pocketdaw_mda_create_Dither, "콘솔"));

       #if PULSE_GPL_PARTS
        auto dragonfly = [&l] (const char* id, const char* name, const char* description, juce::AudioProcessor* (*create)())
        {
            auto p = mda (id, name, description, false, create, "공간");
            p.manufacturer = "Michael Willis";
            p.licence = "GPLv3";
            l.push_back (p);
        };
        dragonfly ("dragonfly-hall", "Dragonfly Hall", "홀 리버브 · 방·스튜디오·홀 프리셋 25개", pocketdaw_create_dragonfly_hall);
        dragonfly ("dragonfly-room", "Dragonfly Room", "작은 방 리버브 · 프리셋 25개", pocketdaw_create_dragonfly_room);
        dragonfly ("dragonfly-plate", "Dragonfly Plate", "플레이트 리버브 (보컬·스네어) · 프리셋 8개", pocketdaw_create_dragonfly_plate);
        dragonfly ("dragonfly-early", "Dragonfly Early Reflections", "초기 반사음만 (공간 위치감) · 8가지", pocketdaw_create_dragonfly_early);
       #endif
        {
            // Neural Amp Modeler: 기타 앰프 캡처(.nam)와 캐비닛 IR(.wav)을 불러 쓰는 앰프 (arm64 네이티브, 지연 0)
            BuiltInPlugin nam;
            nam.id = "nam";
            nam.name = "NAM Amp";
            nam.description = juce::String::fromUTF8 ("Neural Amp Modeler · .nam 앰프 모델 + 캐비닛 IR(.wav) · 지연 0");
            nam.manufacturer = "Steven Atkinson";
            nam.licence = "MIT";
            nam.isInstrument = false;
            nam.create = [] { return pocketdaw_nam::create(); };
            nam.presetExtensions = { "nam", "wav" };
            nam.loadPresetFile = pocketdaw_nam::loadPresetFile;
            nam.category = juce::String::fromUTF8 ("드라이브");
            l.push_back (nam);
        }
        {
            // 공간 울림 (reverb/Space.h). 리버브 버스가 이것을 쓴다
            BuiltInPlugin r;
            r.id = "pulse-reverb";
            r.name = "Pulse Reverb";
            r.description = juce::String::fromUTF8 ("리버브 · 방 · 홀 · 대성당 · 플레이트 · 용수철 · 끊기는 울림 · 반짝임 · 비키기 · 프리셋 ")
                          + juce::String (reverb::PulseReverbProcessor::presets().size()) + juce::String::fromUTF8 ("개");
            r.manufacturer = "Semanti Labs";
            r.licence = ourLicence;
            r.isInstrument = false;
            r.create = [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<reverb::PulseReverbProcessor>()); };
            r.category = juce::String::fromUTF8 ("공간");
            l.push_back (r);
        }
        // 믹스에 쓰는 것들 (mix/)
        const auto ours = [&l] (const char* id, const char* name, const char* category, const juce::String& description, std::function<std::unique_ptr<juce::AudioProcessor>()> create)
        {
            BuiltInPlugin p;
            p.id = id;
            p.name = name;
            p.description = description;
            p.manufacturer = "Semanti Labs";
            p.licence = ourLicence;
            p.isInstrument = false;
            p.create = std::move (create);
            p.category = juce::String::fromUTF8 (category);
            l.push_back (p);
        };
        const auto u8 = [] (const char* t) { return juce::String::fromUTF8 (t); };
        ours ("pulse-eq", "Pulse EQ", "EQ·필터", u8 ("이퀄라이저 · 대역 8개 · 소리가 커질 때만 움직이기 · 가운데/양옆 · 프리셋 ") + juce::String (mix::PulseEqProcessor::presets().size()) + u8 ("개"),
              [] { return std::make_unique<mix::PulseEqProcessor>(); });
        ours ("pulse-comp", "Pulse Comp", "다이내믹", u8 ("컴프레서 네 가지 · 치찰음 누르기 · 소리 없는 틈 지우기 · 다른 트랙에 맞춰 비키기 · 프리셋 ") + juce::String (mix::PulseCompProcessor::presets().size()) + u8 ("개"),
              [] { return std::make_unique<mix::PulseCompProcessor>(); });
        ours ("pulse-shape", "Pulse Shape", "다이내믹", u8 ("박자마다 되풀이되는 곡선 · 펌핑 · 끊기 · 필터 · 좌우 · 프리셋 ") + juce::String (mix::PulseShapeProcessor::shapes().size()) + u8 ("개"),
              [] { return std::make_unique<mix::PulseShapeProcessor>(); });
        ours ("pulse-delay", "Pulse Delay", "공간", u8 ("딜레이 · 박자 · 좌우로 튀기 · 테이프 · 거꾸로 · 번지기 · 비키기 · 프리셋 ") + juce::String (mix::PulseDelayProcessor::presets().size()) + u8 ("개"),
              [] { return std::make_unique<mix::PulseDelayProcessor>(); });
        ours ("pulse-motion", "Pulse Motion", "모듈레이션", u8 ("코러스 · 합주기 · 플랜저 · 페이저 · 도는 스피커 · 비브라토 · 프리셋 ") + juce::String (mix::PulseMotionProcessor::presets().size()) + u8 ("개"),
              [] { return std::make_unique<mix::PulseMotionProcessor>(); });
        ours ("pulse-drive", "Pulse Drive", "드라이브", u8 ("따뜻한 포화 · 진공관 · 퍼즈 · 기타 앰프 셋 · 베이스 앰프 · 테이프 · 프리셋 ") + juce::String (mix::PulseDriveProcessor::presets().size()) + u8 ("개"),
              [] { return std::make_unique<mix::PulseDriveProcessor>(); });
        {
            // 음정 보정 (tune/Retune.h): 목소리의 굵기는 그대로 두고 음만 옮긴다
            BuiltInPlugin tune;
            tune.id = "pulse-tune";
            tune.name = "Pulse Tune";
            tune.description = juce::String::fromUTF8 ("음정 보정 · 키·스케일의 가장 가까운 음으로 · 음 옮기기 · 목소리 굵기");
            tune.manufacturer = "Semanti Labs";
            tune.licence = ourLicence;
            tune.isInstrument = false;
            tune.create = [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<tune::PulseTuneProcessor>()); };
            tune.category = juce::String::fromUTF8 ("음정");
            l.push_back (tune);
        }
        {
            BuiltInPlugin meter;
            meter.id = "pulse-loudness";
            meter.name = "Pulse Loudness";
            meter.description = juce::String::fromUTF8 ("라우드니스 미터 · LUFS (순간·짧은·통합) · LRA · 트루 피크 · 목표 -14/-16/-23");
            meter.manufacturer = "Semanti Labs";
            meter.licence = ourLicence;
            meter.isInstrument = false;
            meter.create = [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<loudness::PulseLoudnessProcessor>()); };
            meter.category = juce::String::fromUTF8 ("미터");
            l.push_back (meter);
        }
        {
            BuiltInPlugin m;
            m.id = "pulse-master";
            m.name = "Pulse Master";
            m.description = juce::String::fromUTF8 ("마스터링 체인 · 톤 4밴드 · 글루 컴프 · 넓이 · 앞보기 리미터 (마스터링 도우미가 값을 정함)");
            m.manufacturer = "Semanti Labs";
            m.licence = ourLicence;
            m.isInstrument = false;
            m.create = [] { return std::unique_ptr<juce::AudioProcessor> (std::make_unique<master::PulseMasterProcessor>()); };
            m.category = juce::String::fromUTF8 ("다이내믹");
            l.push_back (m);
        }
        return l;
    }();
    return list;
}

std::vector<const BuiltInPlugin*> ourEffects()
{
    std::vector<const BuiltInPlugin*> out;
    for (const auto* id : { "pulse-eq", "pulse-comp", "pulse-reverb", "pulse-delay", "pulse-shape", "pulse-drive", "pulse-motion", "pulse-tune", "pulse-master", "pulse-loudness" })
        if (const auto* p = findBuiltIn (id))
            out.push_back (p);
    return out;
}

const BuiltInPlugin* findBuiltIn (const juce::String& id)
{
    for (auto& p : builtInPlugins())
        if (p.id == id)
            return &p;

    return nullptr;
}

juce::String builtInIdentifier (const juce::String& id) { return "pocketdaw:" + id; }

static const BuiltInPlugin* findByIdentifier (const juce::String& identifier)
{
    if (! identifier.startsWith ("pocketdaw:"))
        return nullptr;

    return findBuiltIn (identifier.fromFirstOccurrenceOf (":", false, false));
}

juce::PluginDescription describe (const BuiltInPlugin& p)
{
    juce::PluginDescription d;
    d.name = p.name;
    d.descriptiveName = p.name + " - " + p.description;
    d.pluginFormatName = builtInFormatName;
    d.category = p.isInstrument ? "Synth" : "Effect";
    d.manufacturerName = p.manufacturer;
    d.version = "1.0";
    d.fileOrIdentifier = builtInIdentifier (p.id);
    d.uniqueId = d.deprecatedUid = juce::String ("PocketDAW/" + p.id).hashCode();
    d.isInstrument = p.isInstrument;
    d.numInputChannels = p.isInstrument ? 0 : 2;
    d.numOutputChannels = p.numOutputs;
    d.hasSharedContainer = false;
    d.hasARAExtension = false;
    return d;
}

juce::String builtInIdOf (te::Plugin& plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
        if (auto* p = findByIdentifier (ext->desc.fileOrIdentifier))
            return p->id;

    return {};
}

void registerBuiltIns (te::Engine& engine)
{
    auto& pm = engine.getPluginManager();
    pm.pluginFormatManager.addFormat (std::make_unique<BuiltInFormat>());

    for (auto& p : builtInPlugins())
        pm.knownPluginList.addType (describe (p));
}

//==============================================================================
/** 감싼 프로세서의 파라미터 하나를 그대로 비춘다. */
struct WrappedProcessor::Parameter : public juce::HostedAudioProcessorParameter,
                                     private juce::AudioProcessorParameter::Listener
{
    Parameter (juce::AudioProcessorParameter& p, int index) : inner (p), fallbackId (index)
    {
        inner.addListener (this);
    }

    ~Parameter() override { inner.removeListener (this); }

    juce::String getParameterID() const override
    {
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (&inner))
            return withId->paramID;

        return juce::String (fallbackId);
    }

    float getValue() const override { return inner.getValue(); }

    void setValue (float v) override
    {
        // 호스트(엔진)가 바꾸는 값. 플러그인 래퍼들처럼 값을 넣고 플러그인 내부 리스너에 알린다.
        const juce::ScopedValueSetter<bool> svs (fromHost, true);
        inner.setValue (v);
        inner.sendValueChangedMessageToListeners (v);
    }

    float getDefaultValue() const override { return inner.getDefaultValue(); }
    juce::String getName (int maxLen) const override { return inner.getName (maxLen); }
    juce::String getLabel() const override { return inner.getLabel(); }
    int getNumSteps() const override { return inner.getNumSteps(); }
    bool isDiscrete() const override { return inner.isDiscrete(); }
    bool isBoolean() const override { return inner.isBoolean(); }
    juce::String getText (float v, int maxLen) const override { return inner.getText (v, maxLen); }
    float getValueForText (const juce::String& t) const override { return inner.getValueForText (t); }
    bool isOrientationInverted() const override { return inner.isOrientationInverted(); }
    bool isAutomatable() const override { return inner.isAutomatable(); }
    bool isMetaParameter() const override { return inner.isMetaParameter(); }
    Category getCategory() const override { return inner.getCategory(); }
    juce::StringArray getAllValueStrings() const override { return inner.getAllValueStrings(); }

private:
    // 플러그인 자체 화면이나 MIDI CC로 바뀐 값은 엔진 쪽에 알린다.
    void parameterValueChanged (int, float v) override
    {
        if (! fromHost)
            sendValueChangedMessageToListeners (v);
    }

    void parameterGestureChanged (int, bool starting) override
    {
        if (starting)
            beginChangeGesture();
        else
            endChangeGesture();
    }

    juce::AudioProcessorParameter& inner;
    int fallbackId;
    static inline thread_local bool fromHost = false;
};

juce::AudioProcessor::BusesProperties WrappedProcessor::busesOf (juce::AudioProcessor& p)
{
    BusesProperties props;

    for (const bool isInput : { true, false })
        for (int i = 0; i < p.getBusCount (isInput); ++i)
            if (auto* bus = p.getBus (isInput, i))
                props.addBus (isInput, bus->getName(), bus->getDefaultLayout(), bus->isEnabledByDefault());

    return props;
}

WrappedProcessor::WrappedProcessor (std::unique_ptr<juce::AudioProcessor> p, juce::PluginDescription d, const BuiltInPlugin* info)
    : juce::AudioPluginInstance (busesOf (*p)), inner_ (std::move (p)), desc_ (std::move (d)), info_ (info)
{
    own_ = dynamic_cast<own::Processor*> (inner_.get());
    if (const auto id = info_ != nullptr ? info_->id : juce::String(); id == "pulse-master")
        restsAfter_ = 1.0;
    else if (id.startsWith ("dragonfly-"))
        restsAfter_ = 3.0;
    if (info_ != nullptr && info_->programNames != nullptr)
        programNames_ = info_->programNames (*inner_);

    const auto params = inner_->getParameters();
    for (int i = 0; i < params.size(); ++i)
        addHostedParameter (std::make_unique<Parameter> (*params[i], i));

    setLatencySamples (inner_->getLatencySamples());
}

WrappedProcessor::~WrappedProcessor()
{
    // 파라미터들이 inner_의 파라미터에 리스너로 붙어 있으므로 inner_보다 먼저 정리돼야 한다.
    // (AudioProcessor 기본 소멸자는 inner_ 멤버가 지워진 뒤에 돌기 때문에 여기서 비운다.)
    setHostedParameterTree ({});
    inner_.reset();
}

EditorPtr WrappedProcessor::createInnerEditor()
{
    if (! inner_->hasEditor() || inner_->getActiveEditor() != nullptr)
        return {};

    return EditorPtr (inner_->createEditorAndMakeActive());
}

int WrappedProcessor::getNumPrograms()
{
    return info_ != nullptr && info_->programNames != nullptr ? programNames_.size() : inner_->getNumPrograms();
}

int WrappedProcessor::getCurrentProgram()
{
    return info_ != nullptr && info_->currentProgram != nullptr ? info_->currentProgram (*inner_) : inner_->getCurrentProgram();
}

void WrappedProcessor::setCurrentProgram (int i)
{
    if (info_ != nullptr && info_->loadProgram != nullptr)
        info_->loadProgram (*inner_, i);
    else
        inner_->setCurrentProgram (i);
}

const juce::String WrappedProcessor::getProgramName (int i)
{
    return info_ != nullptr && info_->programNames != nullptr ? programNames_[i] : inner_->getProgramName (i);
}

void WrappedProcessor::prepareToPlay (double sampleRate, int blockSize)
{
    inner_->setBusesLayout (getBusesLayout());
    inner_->setRateAndBufferSizeDetails (sampleRate, blockSize);
    inner_->prepareToPlay (sampleRate, blockSize);
    rate_ = sampleRate;
    quietFor_ = 0;
    setLatencySamples (inner_->getLatencySamples());
}

/** x86에서 플러그인 DSP가 MMX 레지스터를 쓰고 EMMS를 빼먹으면 같은 스레드의 x87 계산(fmod 등)이 NaN이 된다
    (OB-Xf를 돌린 뒤 실제로 그랬다). 내장 악기를 돌린 뒤마다 비워 둔다. ARM(안드로이드)에는 해당 없음. */
static inline void clearMmxState() noexcept
{
   #if JUCE_INTEL && ! JUCE_MSVC
    _mm_empty();
   #endif
}

/** 이만큼(초) 조용하면 쉰다. 0 = 쉬지 않는다 */
double WrappedProcessor::restsAfter() const
{
    return own_ != nullptr ? own_->sleepsAfter() : restsAfter_;
}

bool WrappedProcessor::sleeping() const
{
    const auto after = restsAfter();
    return after > 0.0 && quietFor_ > after * rate_;
}

void WrappedProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const juce::ScopedNoDenormals noDenormals;
    // 플러그인은 프리셋을 바꾸거나 제 엔진을 따로 돌리는 동안 소리를 멈춰 달라고 한다 (getCallbackLock · suspendProcessing).
    // 지키는 것은 부르는 쪽의 일인데 빠져 있어서, 재생 중에 VitaRM 프리셋을 바꾸면 소리 스레드가 반쯤 바뀐 엔진을 돌릴 수 있었다.
    // 재생 중에는 기다리지 않고 그 블록만 조용히 지나간다. 렌더할 때는 기다린다.
    const auto& lock = inner_->getCallbackLock();
    if (isNonRealtime())
        lock.enter();
    else if (! lock.tryEnter())
    {
        buffer.clear();
        return;
    }
    const juce::ScopeGuard unlock { [&lock] { lock.exit(); } };
    if (inner_->isSuspended())
    {
        buffer.clear();
        return;
    }
    // 들어오는 것도 나가는 것도 한참 조용한 이펙트는 다음 소리가 올 때까지 쉰다 (멈춰 있을 때, 노래에서 그 악기가 쉴 때)
    const auto quiet = [&buffer] (int channels)
    {
        for (int c = 0; c < juce::jmin (channels, buffer.getNumChannels()); ++c)
            if (buffer.getMagnitude (c, 0, buffer.getNumSamples()) > 1.0e-6f)
                return false;
        return true;
    };
    const auto mayRest = restsAfter() > 0.0 && quiet (getTotalNumInputChannels());
    if (mayRest && sleeping())
    {
        buffer.clear();
        return;
    }
    inner_->setPlayHead (getPlayHead());
    inner_->setNonRealtime (isNonRealtime());
    inner_->processBlock (buffer, midi);
    clearMmxState();
    quietFor_ = mayRest && quiet (getTotalNumOutputChannels()) ? quietFor_ + buffer.getNumSamples() : 0;
}

void WrappedProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    inner_->processBlockBypassed (buffer, midi);
    clearMmxState();
}

//==============================================================================
void BuiltInFormat::findAllTypesForFile (juce::OwnedArray<juce::PluginDescription>& results, const juce::String& id)
{
    if (auto* p = findByIdentifier (id))
        results.add (new juce::PluginDescription (describe (*p)));
}

bool BuiltInFormat::fileMightContainThisPluginType (const juce::String& id)
{
    return findByIdentifier (id) != nullptr;
}

juce::String BuiltInFormat::getNameOfPluginFromIdentifier (const juce::String& id)
{
    if (auto* p = findByIdentifier (id))
        return p->name;

    return id;
}

bool BuiltInFormat::doesPluginStillExist (const juce::PluginDescription& d)
{
    return findByIdentifier (d.fileOrIdentifier) != nullptr;
}

juce::StringArray BuiltInFormat::searchPathsForPlugins (const juce::FileSearchPath&, bool, bool)
{
    juce::StringArray ids;
    for (auto& p : builtInPlugins())
        ids.add (builtInIdentifier (p.id));

    return ids;
}

void BuiltInFormat::createPluginInstance (const juce::PluginDescription& d, double sampleRate, int blockSize,
                                          PluginCreationCallback callback)
{
    auto* p = findByIdentifier (d.fileOrIdentifier);
    if (p == nullptr)
    {
        callback (nullptr, juce::String::fromUTF8 ("PocketDAW 내장 플러그인이 아니에요: ") + d.fileOrIdentifier);
        return;
    }

    auto processor = p->create();
    if (processor == nullptr)
    {
        callback (nullptr, p->name + juce::String::fromUTF8 ("을(를) 만들지 못했어요"));
        return;
    }

    processor->setRateAndBufferSizeDetails (sampleRate, blockSize);
    callback (std::make_unique<WrappedProcessor> (std::move (processor), describe (*p), p), {});
}

} // namespace pd
