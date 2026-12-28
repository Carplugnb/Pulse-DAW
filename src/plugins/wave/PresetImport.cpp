// .vital 프리셋 → Pulse Wave (PresetImport.h)
#include "PresetImport.h"
#include "Params.h"
#include "PulseWave.h"
#include <map>
#include <set>

namespace pd::wave
{
namespace
{
using juce::String;

/** 파일의 값 하나 (없으면 otherwise) */
struct Settings
{
    const juce::var& all;
    float get (const String& id, float otherwise = 0.0f) const
    {
        const auto& v = all[juce::Identifier (id)];
        return v.isVoid() ? otherwise : (float) (double) v;
    }
    bool on (const String& id) const { return get (id) > 0.5f; }
};

const std::vector<own::Knob>& knobs()
{
    static const auto k = knobTable();
    return k;
}

Range rangeOf (int p)
{
    const auto& k = knobs()[(size_t) p];
    return { k.low, k.high, k.centre > 0.0f && k.low > 0.0f }; // PulseWave.cpp 와 같은 규칙
}

float fourth (float x) { x = juce::jmax (0.0f, x); return x * x * x * x; } // 엔벨로프의 시간은 초의 네제곱근으로 적혀 있다
float hertzOfNote (float note) { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }

/** 구부러진 선 (powers): -는 처음에 빨리, +는 나중에 빨리 */
float bent (float t, float power)
{
    return std::abs (power) < 0.01f ? t : (std::exp (power * t) - 1.0f) / (std::exp (power) - 1.0f);
}

//==============================================================================
/** 파형 표: 열쇠 프레임(자리 0…256)들 사이를 이어 고른 간격의 프레임으로 */
std::shared_ptr<Imported> tableFrom (const juce::var& table, juce::StringArray& left)
{
    struct Key { float at; std::vector<float> wave; };
    std::vector<Key> keys;
    auto hold = false;
    const auto* groups = table["groups"].getArray();
    if (groups == nullptr || groups->isEmpty())
        return nullptr;
    if (groups->size() > 1)
        left.addIfNotAlreadyThere (String::fromUTF8 ("겹친 파형 표"));
    const auto* parts = groups->getReference (0)["components"].getArray();
    if (parts == nullptr)
        return nullptr;
    for (const auto& part : *parts)
    {
        const auto kind = part["type"].toString();
        const auto* frames = part["keyframes"].getArray();
        if (frames == nullptr)
            continue;
        if (kind == "Wave Source" && keys.empty())
        {
            hold = (int) part["interpolation"] == 0;
            for (const auto& f : *frames)
            {
                juce::MemoryOutputStream raw;
                if (! juce::Base64::convertFromBase64 (raw, f["wave_data"].toString()) || raw.getDataSize() < 2048 * sizeof (float))
                    continue;
                Key k { (float) (double) f["position"], {} };
                const auto* bytes = static_cast<const char*> (raw.getData());
                for (int i = 0; i < 2048; ++i)
                {
                    const auto v = juce::ByteOrder::littleEndianInt (bytes + i * 4);
                    float x;
                    std::memcpy (&x, &v, sizeof (x));
                    k.wave.push_back (std::isfinite (x) ? juce::jlimit (-8.0f, 8.0f, x) : 0.0f);
                }
                keys.push_back (std::move (k));
            }
        }
        else if (kind == "Line Source" && keys.empty())
        {
            for (const auto& f : *frames)
            {
                const auto* points = f["line"]["points"].getArray();
                const auto* powers = f["line"]["powers"].getArray();
                const auto n = points != nullptr ? points->size() / 2 : 0;
                if (n < 2)
                    continue;
                Key k { (float) (double) f["position"], {} };
                for (int i = 0, seg = 0; i < 2048; ++i)
                {
                    const auto x = (float) i / 2048.0f;
                    const auto px = [&] (int j) { return (float) (double) points->getReference (j * 2); };
                    const auto py = [&] (int j) { return (float) (double) points->getReference (j * 2 + 1); };
                    while (seg < n - 2 && x >= px (seg + 1))
                        ++seg;
                    const auto span = juce::jmax (1.0e-6f, px (seg + 1) - px (seg));
                    const auto t = juce::jlimit (0.0f, 1.0f, (x - px (seg)) / span);
                    const auto y = py (seg) + (py (seg + 1) - py (seg)) * bent (t, powers != nullptr && seg < powers->size() ? (float) (double) powers->getReference (seg) : 0.0f);
                    k.wave.push_back (y * 2.0f - 1.0f);
                }
                keys.push_back (std::move (k));
            }
        }
        else if (frames->size() > 0)
            left.addIfNotAlreadyThere (String::fromUTF8 ("파형 표 가공"));
    }
    if (keys.empty())
        return nullptr;
    std::sort (keys.begin(), keys.end(), [] (const Key& a, const Key& b) { return a.at < b.at; });

    auto out = std::make_shared<Imported>();
    out->name = table["name"].toString();
    out->cycle = 2048;
    const auto count = keys.size() == 1 ? 1 : 33; // 자리 256칸을 여덟 칸마다 하나씩
    auto peak = 1.0e-6f;
    for (int f = 0; f < count; ++f)
    {
        const auto at = 8.0f * (float) f;
        size_t next = 0;
        while (next < keys.size() && keys[next].at <= at)
            ++next;
        const auto& a = keys[next == 0 ? 0 : next - 1];
        const auto& b = keys[juce::jmin (next, keys.size() - 1)];
        const auto t = hold || b.at <= a.at ? 0.0f : juce::jlimit (0.0f, 1.0f, (at - a.at) / (b.at - a.at));
        for (size_t i = 0; i < 2048; ++i)
        {
            const auto v = a.wave[i] + (b.wave[i] - a.wave[i]) * t;
            peak = juce::jmax (peak, std::abs (v));
            out->samples.push_back (v);
        }
    }
    for (auto& v : out->samples) // 16비트로 담으므로 크기를 맞춘다
        v /= peak;
    return out;
}

/** 박자에 맞춘 빠르기의 이름 번호 (32/1 부터 1/64) 와 맞추는 방식 → 우리 목록에서 가장 가까운 것 */
int beatsIndex (int tempo, int sync)
{
    if (tempo <= 0)
        return 1;
    auto beats = 4.0f * std::exp2 (6.0f - (float) tempo); // 6 = 1/1 (네 박)
    beats *= sync == 2 ? 1.5f : sync == 3 ? 2.0f / 3.0f : 1.0f;
    auto best = 1;
    for (int i = 2; i <= 15; ++i)
        if (std::abs (std::log2 (beatLength (i) / beats)) < std::abs (std::log2 (beatLength (best) / beats)) - 0.001f)
            best = i;
    return best;
}

// 아래는 두 신스로 같은 음을 내어 재며 맞춘 것 (PD_MEASURE=1 PD_SELFTEST_ONLY=standins)

/** 울림 손잡이(0…1) → 우리 것. 옥타브마다의 크기가 1 dB 남짓 안에서 같다 */
float resonance (float r, bool steep) { return juce::jlimit (0.0f, 0.95f, r * (0.18f + r * (0.45f + r * 0.38f)) * (steep ? 1.1f : 1.0f)); }
/** 그쪽 필터는 울림을 올린 만큼 소리를 줄인다 (dB) */
float filterLoss (float r, bool steep) { return steep ? 0.5f + r * (12.7f - 12.0f * r) : 1.6f + 8.3f * r; }
/** 그쪽은 음량 엔벨로프의 값을 제곱해서 쓴다. 제곱한 곡선과 가운데에서 만나는 우리 곡선의 휜 정도 (0…1).
    power: 그쪽 곡선이 휜 정도, sustain: 내려가다 멈추는 값 (끝까지 내려가면 0) */
float squaredCurve (float power, float sustain)
{
    const auto half = 1.0f / (1.0f + std::exp (power * 0.5f)); // 지수 곡선은 절반의 시간에 이만큼 남는다
    const auto there = sustain + (1.0f - sustain) * half;
    const auto left = juce::jlimit (0.002f, 0.49f, (there * there - sustain * sustain) / juce::jmax (0.01f, 1.0f - sustain * sustain));
    return juce::jlimit (0.0f, 1.0f, -2.0f * std::log (left / (1.0f - left)) / 9.0f);
}
/** 그쪽 드라이브는 민 만큼 커지고, 우리 것은 크기를 맞춰 준다 (dB) */
float driveGain (float d) { return d <= 0.0f ? -2.4f : -2.4f + d * (0.346f + 0.01215f * d); }
} // namespace

//==============================================================================
std::unique_ptr<juce::XmlElement> fromVital (const juce::var& preset, juce::StringArray* leftOut)
{
    const auto& all = preset["settings"];
    if (! all.isObject() || all["env_1_attack"].isVoid() || all["osc_1_level"].isVoid())
        return nullptr;
    const Settings s { all };
    juce::StringArray left;
    std::array<float, numParams> v {};
    for (int i = 0; i < numParams; ++i)
        v[(size_t) i] = knobs()[(size_t) i].start;
    const auto set = [&v] (int p, float x)
    {
        const auto r = rangeOf (p);
        v[(size_t) p] = juce::jlimit (r.low, r.high, x);
    };
    auto xml = std::make_unique<juce::XmlElement> ("Pulse");
    xml->setAttribute ("plugin", "pulse-wave");

    // ---- 오실레이터: 셋 가운데 켜진 것 둘을 A · B 에. 셋 다 켜졌으면 가장 작은 소리를 뺀다 ----
    const auto osc = [] (int o, const char* what) { return "osc_" + String (o + 1) + "_" + what; };
    std::vector<int> used;
    for (int o = 0; o < 3; ++o)
        if (s.on (osc (o, "on")) && s.get (osc (o, "level")) > 0.01f)
            used.push_back (o);
    if (used.size() > 2)
    {
        used.erase (std::min_element (used.begin(), used.end(), [&] (int a, int b) { return s.get (osc (a, "level")) < s.get (osc (b, "level")); }));
        left.add (String::fromUTF8 ("세 번째 오실레이터"));
    }
    int seatOf[3] = { -1, -1, -1 };
    set (aOn, 0);
    const auto shift = s.get ("voice_transpose") + s.get ("voice_tune");
    const auto* tables = all["wavetables"].getArray();
    for (int seat = 0; seat < (int) used.size(); ++seat)
    {
        const auto o = used[(size_t) seat];
        const auto at = seat * oscSize;
        seatOf[o] = seat;
        set (aOn + at, 1);
        set (aPos + at, s.get (osc (o, "wave_frame")) / 256.0f);
        set (aSemi + at, s.get (osc (o, "transpose")) + std::round (shift));
        set (aFine + at, (s.get (osc (o, "tune")) + shift - std::round (shift)) * 100.0f);
        set (aPan + at, s.get (osc (o, "pan")));
        set (aVoices + at, s.get (osc (o, "unison_voices"), 1.0f));
        const auto spread = s.get (osc (o, "unison_detune"));
        set (aDetune + at, spread * spread * s.get (osc (o, "detune_range"), 2.0f)); // 백분율(제곱근으로 적힌) × 반음
        set (aBlend + at, s.get (osc (o, "unison_blend"), 0.8f));
        set (aSpread + at, s.get (osc (o, "stereo_spread"), 1.0f));
        set (aRandom + at, s.get (osc (o, "random_phase"), 1.0f));
        const auto kind = (int) s.get (osc (o, "distortion_type"));
        const auto amount = s.get (osc (o, "distortion_amount"), 0.5f);
        const auto warp = kind == 1 ? syncWarp : kind == 3 ? stepWarp : kind == 4 ? bendWarp : kind == 5 || kind == 6 ? squeezeWarp : kind == 7 || kind == 8 ? fmWarp : kind == 10 || kind == 11 ? ringWarp : noWarp;
        set (aWarp + at, (float) warp);
        set (aWarpAmount + at, warp == noWarp ? 0.0f : warp == bendWarp || warp == squeezeWarp ? std::abs (amount - 0.5f) * 2.0f : amount);
        if (kind != 0 && warp == noWarp)
            left.addIfNotAlreadyThere (String::fromUTF8 ("파형 비틀기 일부"));
        if (s.get (osc (o, "spectral_morph_type")) > 0.5f)
            left.addIfNotAlreadyThere (String::fromUTF8 ("스펙트럼 비틀기"));
        // 보낼 곳: 새 파일은 osc_1_destination, 옛 파일은 filter_1_osc1_input
        auto to = (int) s.get (osc (o, "destination"), (float) juce::jmin (o, 1));
        if (all[juce::Identifier (osc (o, "destination"))].isVoid() || ! all[juce::Identifier ("filter_1_osc1_input")].isVoid())
        {
            const auto one = s.on ("filter_1_osc" + String (o + 1) + "_input"), two = s.on ("filter_2_osc" + String (o + 1) + "_input");
            if (one || two)
                to = one && two ? 2 : one ? 0 : 1;
        }
        set (aRoute + at, to == 0 ? toFilter1 : to == 1 ? toFilter2 : to == 2 ? toBoth : direct);
        // 음량은 제곱해서 쓰는 것이 같다. 필터를 지나며 줄어드는 만큼과, 두 겹일 때 우리 쪽이 큰 만큼을 뺀다
        auto less = s.get (osc (o, "unison_voices"), 1.0f) > 1.5f && s.get (osc (o, "unison_voices")) < 2.5f ? 3.0f : 0.0f;
        for (int f = 0; f < 2; ++f)
            if (const auto id = "filter_" + String (f + 1) + "_"; (to == f || to == 2) && s.on (id + "on") && s.get (id + "model") < 4.5f)
                less += filterLoss (s.get (id + "resonance", 0.5f), (int) s.get (id + "style") == 1) * s.get (id + "mix", 1.0f) * (to == 2 ? 0.5f : 1.0f);
        set (aLevel + at, s.get (osc (o, "level"), 0.707f) * std::pow (10.0f, -less / 40.0f));

        const auto own = tables != nullptr && o < tables->size() ? tableFrom (tables->getReference (o), left) : nullptr;
        auto* t = xml->createNewChildElement ("Table");
        t->setAttribute ("osc", seat);
        t->setAttribute ("id", own != nullptr ? "own" : "basic");
        if (own != nullptr)
        {
            t->setAttribute ("name", own->name);
            t->setAttribute ("cycle", own->cycle);
            t->setAttribute ("data", packed (own->samples));
        }
        else
            set (aPos + at, 0.6667f); // 톱니
    }
    if (s.on ("sample_on"))
    {
        const auto name = all["sample"]["name"].toString();
        if (name.containsIgnoreCase ("noise"))
        {
            set (noiseLevel, s.get ("sample_level"));
            set (noiseKind, name.containsIgnoreCase ("pink") ? 1.0f : name.containsIgnoreCase ("brown") ? 2.0f : 0.0f);
            set (noiseTone, 1.0f);
            const auto to = (int) s.get ("sample_destination", 3.0f);
            set (noiseRoute, to == 0 ? toFilter1 : to == 1 ? toFilter2 : to == 2 ? toBoth : direct);
        }
        else
            left.add (String::fromUTF8 ("담긴 샘플"));
    }

    // ---- 필터 ----
    for (int f = 0; f < 2; ++f)
    {
        const auto id = [f] (const char* what) { return "filter_" + String (f + 1) + "_" + what; };
        const auto at = f * filterSize;
        if (! s.on (id ("on")))
        {
            set (f1Kind + at, filterOff);
            continue;
        }
        const auto model = (int) s.get (id ("model")), style = (int) s.get (id ("style"));
        const auto blend = s.get (id ("blend"));
        auto kind = low24;
        if (model == 5)
            kind = vowelFilter;
        else if (model == 6)
            kind = comb;
        else if (model == 7)
            kind = phaserFilter;
        else if (style == 2)
            kind = notch;
        else if (blend > 1.4f)
            kind = style == 0 ? high12 : high24;
        else if (blend > 0.6f)
            kind = band12;
        else
            kind = model == 2 && style == 1 ? ladder : style == 0 ? low12 : low24;
        set (f1Kind + at, (float) kind);
        set (f1Cut + at, hertzOfNote (s.get (id ("cutoff"), 60.0f)));
        set (f1Reso + at, resonance (s.get (id ("resonance"), 0.5f), style == 1));
        set (f1Drive + at, s.get (id ("drive")));
        set (f1Key + at, s.get (id ("keytrack")));
        set (f1Mix + at, s.get (id ("mix"), 1.0f));
    }
    set (filterOrder, s.on ("filter_2_filter_input") || s.on ("filter_1_filter_input") ? 0.0f : 1.0f);

    // ---- 모듈레이션에서 쓰는 엔벨로프와 LFO 를 골라 자리를 준다 ----
    struct Wire { String from, to; float amount; bool bipolar; };
    std::vector<Wire> wires;
    if (const auto* list = all["modulations"].getArray())
        for (int i = 0; i < list->size(); ++i)
        {
            const auto id = "modulation_" + String (i + 1) + "_";
            const auto from = list->getReference (i)["source"].toString(), to = list->getReference (i)["destination"].toString();
            const auto amount = s.get (id + "amount");
            if (from.isNotEmpty() && to.isNotEmpty() && std::abs (amount) > 0.0005f && ! s.on (id + "bypass"))
                wires.push_back ({ from, to, amount, s.on (id + "bipolar") });
        }
    std::map<String, int> envSeat { { "env_1", 0 } }, lfoSeat;
    for (const auto& w : wires)
    {
        if (w.from.startsWith ("env_") && envSeat.count (w.from) == 0 && envSeat.size() < 3)
            envSeat.insert ({ w.from, (int) envSeat.size() });
        if ((w.from.startsWith ("lfo_") || w.from.startsWith ("random_")) && lfoSeat.count (w.from) == 0 && lfoSeat.size() < 4)
            lfoSeat.insert ({ w.from, (int) lfoSeat.size() });
    }
    for (const auto& [name, seat] : envSeat)
    {
        const auto at = seat * envSize;
        // 음량을 움직이는 것은 제곱해서 쓴다: 빨리 사라지고 천천히 커진다
        const auto loud = seat == 0;
        const auto sustain = s.get (name + "_sustain", 1.0f);
        set (e1A + at, fourth (s.get (name + "_attack", 0.1495f)) * (loud ? 1.35f : 1.0f));
        set (e1H + at, fourth (s.get (name + "_hold")));
        set (e1D + at, fourth (s.get (name + "_decay", 1.0f)));
        set (e1S + at, loud ? sustain * sustain : sustain);
        set (e1R + at, fourth (s.get (name + "_release", 0.5476f)));
        const auto falls = sustain < 0.99f; // 내려가는 곳이 있으면 거기에, 없으면 꺼지는 곳에 맞춘다
        const auto bend = juce::jmax (0.0f, -s.get (name + (falls ? "_decay_power" : "_release_power"), -2.0f));
        set (e1Curve + at, loud ? squaredCurve (bend, falls ? sustain : 0.0f) : bend / 9.0f); // 휘는 꼴은 같은 지수 곡선이다
    }
    for (const auto& [name, seat] : lfoSeat)
    {
        const auto at = seat * lfoSize;
        const auto sync = (int) s.get (name + "_sync", 1.0f);
        set (l1Rate + at, std::exp2 (s.get (name + "_frequency", 1.0f)));
        set (l1Sync + at, sync >= 1 && sync <= 3 ? (float) beatsIndex ((int) s.get (name + "_tempo", 7.0f), sync) : 0.0f);
        set (l1Rise + at, s.get (name + "_fade_time"));
        const auto how = (int) s.get (name + "_sync_type");
        set (l1Mode + at, how == 1 ? 1.0f : how == 2 || how == 3 ? 2.0f : 0.0f);
        if (name.startsWith ("random_"))
        {
            set (l1Shape + at, (int) s.get (name + "_style") == 1 ? 5.0f : 6.0f);
            continue;
        }
        set (l1Shape + at, 7.0f);
        const auto* lfos = all["lfos"].getArray();
        const auto index = name.fromLastOccurrenceOf ("_", false, false).getIntValue() - 1;
        const auto* points = lfos != nullptr && juce::isPositiveAndBelow (index, lfos->size()) ? lfos->getReference (index)["points"].getArray() : nullptr;
        if (points == nullptr || points->size() < 4)
        {
            set (l1Shape + at, 1.0f);
            continue;
        }
        const auto* powers = lfos->getReference (index)["powers"].getArray();
        String text;
        const auto put = [&text] (float x, float y) { text << (text.isEmpty() ? "" : " ") << String (x, 4) << "," << String (1.0f - 2.0f * y, 4); }; // 위가 0 이다
        for (int i = 0; i + 1 < points->size(); i += 2)
        {
            const auto x = (float) (double) points->getReference (i), y = (float) (double) points->getReference (i + 1);
            put (x, y);
            if (i + 3 >= points->size())
                break;
            const auto x2 = (float) (double) points->getReference (i + 2), y2 = (float) (double) points->getReference (i + 3);
            const auto power = powers != nullptr && i / 2 < powers->size() ? (float) (double) powers->getReference (i / 2) : 0.0f;
            if (std::abs (power) > 0.3f && x2 - x > 0.01f && std::abs (y2 - y) > 0.02f)
                for (int k = 1; k < 6; ++k)
                    put (x + (x2 - x) * (float) k / 6.0f, y + (y2 - y) * bent ((float) k / 6.0f, power));
        }
        auto* d = xml->createNewChildElement ("Draw");
        d->setAttribute ("lfo", seat);
        d->setAttribute ("points", text);
    }

    // ---- 모듈레이션 ----
    const auto targetOf = [&] (const String& to, float& scale) -> int
    {
        scale = 1.0f;
        for (int o = 0; o < 3; ++o)
            if (to.startsWith (osc (o, "")))
            {
                if (seatOf[o] < 0)
                    return -1;
                const auto at = seatOf[o] * oscSize;
                const auto what = to.fromFirstOccurrenceOf (osc (o, ""), false, false);
                if (what == "wave_frame")        return aPos + at;
                if (what == "level")             return aLevel + at;
                if (what == "pan")               return aPan + at;
                if (what == "transpose")         { scale = 96.0f / 72.0f; return aSemi + at; }
                if (what == "tune")              return aFine + at;
                if (what == "unison_detune")     { scale = 0.8f; return aDetune + at; }
                if (what == "unison_blend")      return aBlend + at;
                if (what == "stereo_spread")     return aSpread + at;
                if (what == "distortion_amount") return aWarpAmount + at;
                return -1;
            }
        for (int f = 0; f < 2; ++f)
        {
            const auto id = "filter_" + String (f + 1) + "_";
            if (! to.startsWith (id))
                continue;
            const auto at = f * filterSize;
            const auto what = to.fromFirstOccurrenceOf (id, false, false);
            if (what == "cutoff")    { scale = 128.0f / (12.0f * std::log2 (1000.0f)); return f1Cut + at; }
            if (what == "resonance") { scale = 0.8f; return f1Reso + at; }
            if (what == "drive")     { scale = 20.0f / 24.0f; return f1Drive + at; }
            if (what == "mix")       return f1Mix + at;
            return -1;
        }
        for (const auto& [name, seat] : lfoSeat)
            if (to == name + "_frequency" || to == name + "_tempo")
            {
                scale = 16.0f / std::log2 (40.0f / 0.02f);
                return l1Rate + seat * lfoSize;
            }
        if (to == "voice_transpose")   { scale = 4.0f; return tune; }
        if (to == "voice_tune")        { scale = 2.0f / 24.0f; return tune; }
        if (to == "sample_level")      return noiseLevel;
        if (to == "distortion_drive")  return driveAmount;
        if (to == "distortion_mix")    return driveMix;
        if (to == "chorus_dry_wet")    return chorusMix;
        if (to == "phaser_dry_wet")    return phaserMix;
        if (to == "delay_dry_wet")     return delayMix;
        if (to == "delay_feedback")    return delayFeedback;
        if (to == "reverb_dry_wet")    return reverbMix;
        return -1;
    };
    const auto sourceOf = [&] (const String& from) -> int
    {
        if (const auto e = envSeat.find (from); e != envSeat.end())
            return env1 + e->second;
        if (const auto l = lfoSeat.find (from); l != lfoSeat.end())
            return lfo1 + l->second;
        for (int i = 0; i < 4; ++i)
            if (from == "macro_control_" + String (i + 1))
                return macroA + i;
        return from == "velocity" ? velocitySource : from == "note" ? keySource : from == "mod_wheel" ? wheel : from == "aftertouch" ? pressure : off;
    };
    int links = 0;
    for (const auto& w : wires)
    {
        auto scale = 1.0f;
        const auto target = targetOf (w.to, scale);
        const auto source = sourceOf (w.from);
        if (target < 0 || source == off || ! canMove (target))
        {
            left.addIfNotAlreadyThere (String::fromUTF8 ("모듈레이션 일부"));
            continue;
        }
        auto amount = w.amount * scale, offset = 0.0f;
        const auto swings = source >= lfo1 && source <= lfo4; // 우리 LFO 는 -1…1, 그쪽은 0…1
        if (swings)
        {
            amount *= 0.5f;
            offset = w.bipolar ? 0.0f : amount;
        }
        else if (source == keySource) // 우리 것은 가운데 도에서 0, 네 옥타브 위에서 1. 그쪽은 음 번호 / 128
        {
            offset = amount * (60.0f / 128.0f - (w.bipolar ? 0.5f : 0.0f));
            amount *= 48.0f / 128.0f;
        }
        else if (w.bipolar)
            offset = -0.5f * amount;
        if (offset != 0.0f)
            v[(size_t) target] = moved (rangeOf (target), v[(size_t) target], offset);
        if (++links > maxLinks)
        {
            left.addIfNotAlreadyThere (String::fromUTF8 ("모듈레이션 일부"));
            break;
        }
        auto* e = xml->createNewChildElement ("Link");
        e->setAttribute ("from", sourceId (source));
        e->setAttribute ("to", knobs()[(size_t) target].id);
        e->setAttribute ("amount", (double) juce::jlimit (-1.0f, 1.0f, amount));
    }
    for (int i = 0; i < 4; ++i)
    {
        set (macro1 + i, s.get ("macro_control_" + String (i + 1)));
        const auto name = preset[juce::Identifier ("macro" + String (i + 1))].toString();
        if (name.isNotEmpty() && ! name.startsWithIgnoreCase ("macro "))
            xml->setAttribute ("macro" + String (i + 1), name);
    }

    // ---- 연주 ----
    const auto voices = s.get ("polyphony", 8.0f);
    set (voiceCount, juce::jmax (1.0f, voices));
    set (voiceMode, voices > 1.5f ? 0.0f : s.on ("legato") ? 2.0f : 1.0f);
    const auto slide = s.get ("portamento_time", -10.0f);
    set (glide, slide < -9.0f ? 0.0f : std::exp2 (slide));
    set (glideAlways, s.on ("portamento_force") ? 1.0f : 0.0f);
    set (bendRange, s.get ("pitch_bend_range", 2.0f));
    set (velocity, s.get ("velocity_track"));
    set (drift, 0.0f);
    set (volume, std::sqrt (juce::jmax (0.0f, s.get ("volume", 5473.04f))) - 80.0f + 6.0f + 3.0f // 처음 값(-6 dB)에서 같은 크기가 되게
                 + (s.on ("distortion_on") ? driveGain (s.get ("distortion_drive")) * s.get ("distortion_mix", 1.0f) : 0.0f)
                 + (s.on ("delay_on") ? 4.0f * juce::jmin (0.5f, s.get ("delay_dry_wet", 0.33f)) : 0.0f)
                 - (s.on ("reverb_on") ? 6.0f * juce::jmin (0.5f, s.get ("reverb_dry_wet", 0.25f)) : 0.0f));

    // ---- 이펙트 ----
    if (s.on ("distortion_on"))
    {
        static constexpr float kinds[] = { 0, 2, 3, 3, 4, 4 };
        set (driveKind, kinds[juce::jlimit (0, 5, (int) s.get ("distortion_type"))]);
        set (driveAmount, (s.get ("distortion_drive") + 6.0f) / 36.0f);
        set (driveMix, s.get ("distortion_mix", 1.0f));
    }
    if (s.on ("compressor_on"))
        set (squash, 0.6f * s.get ("compressor_mix", 1.0f));
    if (s.on ("chorus_on"))
    {
        set (chorusMix, s.get ("chorus_dry_wet", 0.5f));
        set (chorusDepth, s.get ("chorus_mod_depth", 0.5f));
        set (chorusRate, (int) s.get ("chorus_sync", 1.0f) == 0 ? std::exp2 (s.get ("chorus_frequency", -3.0f)) * 4.0f : 0.4f);
    }
    if (s.on ("phaser_on"))
    {
        set (phaserMix, s.get ("phaser_dry_wet", 1.0f) * 0.5f);
        set (phaserFeedback, s.get ("phaser_feedback", 0.5f));
        set (phaserDepth, s.get ("phaser_mod_depth", 24.0f) / 48.0f);
        set (phaserRate, (int) s.get ("phaser_sync", 1.0f) == 0 ? std::exp2 (s.get ("phaser_frequency", -3.0f)) : 0.25f);
    }
    if (s.on ("delay_on"))
    {
        set (delayMix, s.get ("delay_dry_wet", 0.33f));
        set (delayFeedback, s.get ("delay_feedback", 0.5f));
        const auto sync = (int) s.get ("delay_sync", 1.0f);
        set (delayTime, sync == 0 ? 10.0f : (float) beatsIndex ((int) s.get ("delay_tempo", 9.0f), sync));
    }
    if (s.on ("reverb_on"))
    {
        set (reverbMix, s.get ("reverb_dry_wet", 0.25f));
        set (reverbDecay, std::exp2 (s.get ("reverb_decay_time")) * 1.6f);
        set (reverbSize, s.get ("reverb_size", 0.5f));
    }
    if (s.on ("eq_on"))
    {
        set (eqLow, s.get ("eq_low_gain"));
        set (eqMid, s.get ("eq_band_gain"));
        set (eqHigh, s.get ("eq_high_gain"));
    }
    if (s.on ("filter_fx_on") || s.on ("flanger_on"))
        left.add (String::fromUTF8 ("이펙트 일부"));

    for (int i = 0; i < numParams; ++i)
        xml->setAttribute (knobs()[(size_t) i].id, (double) v[(size_t) i]);
    if (leftOut != nullptr)
        *leftOut = left;
    return xml;
}

bool loadVitalFile (juce::AudioProcessor& pulseWave, const juce::File& file, juce::String& error)
{
    const auto xml = fromVital (juce::JSON::parse (file.loadFileAsString()));
    if (xml == nullptr)
    {
        error = juce::String::fromUTF8 ("읽을 수 있는 .vital 프리셋이 아니에요");
        return false;
    }
    juce::MemoryBlock data;
    juce::AudioProcessor::copyXmlToBinary (*xml, data);
    pulseWave.setStateInformation (data.getData(), (int) data.getSize());
    return true;
}

} // namespace pd::wave
