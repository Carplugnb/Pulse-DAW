#include "PulseWave.h"
#include "../BlockLock.h"
#include "../../engine/AppAssets.h"
#include <juce_audio_formats/juce_audio_formats.h>

namespace pd::wave
{

TableStore& TableStore::get()
{
    static TableStore store;
    return store;
}

std::shared_ptr<const Table> TableStore::find (const std::string& id)
{
    const juce::ScopedLock sl (lock_);
    if (const auto known = known_.find (id); known != known_.end())
        if (auto alive = known->second.lock())
            return alive;
    for (const auto& r : recipe::all())
        if (id == r.id)
        {
            Builder b (r.frames);
            for (int f = 0; f < r.frames; ++f)
                r.make (b, f, r.frames > 1 ? (float) f / (float) (r.frames - 1) : 0.0f);
            auto table = b.finish (r.id, r.name);
            known_[id] = table;
            recent_.push_back (table);
            if (recent_.size() > 6)
                recent_.erase (recent_.begin());
            return table;
        }
    return nullptr;
}

std::shared_ptr<const Table> TableStore::make (const juce::String& name, const std::vector<float>& samples, int cycle)
{
    if (cycle < 8 || (int) samples.size() < cycle)
        return nullptr;
    const auto id = "own:" + juce::String::toHexString (juce::String (juce::Base64::toBase64 (samples.data(), samples.size() * sizeof (float))).hashCode64()).toStdString();
    const juce::ScopedLock sl (lock_);
    if (const auto known = known_.find (id); known != known_.end())
        if (auto alive = known->second.lock())
            return alive;
    const auto frames = (int) samples.size() / cycle;
    Builder b (frames);
    for (int f = 0; f < frames; ++f)
        b.frame (f, std::vector<float> (samples.begin() + f * cycle, samples.begin() + (f + 1) * cycle));
    auto table = b.finish (id, name.toStdString());
    known_[id] = table;
    return table;
}

//==============================================================================
namespace
{
int sourceFromId (const juce::String& id)
{
    for (int s = 0; s < numSources; ++s)
        if (id == sourceId (s))
            return s;
    return off;
}

const std::vector<own::Knob>& knobs()
{
    static const auto k = knobTable();
    return k;
}
int paramFromId (const juce::String& id)
{
    for (int i = 0; i < numParams; ++i)
        if (id == knobs()[(size_t) i].id)
            return i;
    return -1;
}

std::vector<juce::Point<float>> pointsFrom (const juce::String& text)
{
    std::vector<juce::Point<float>> out;
    for (const auto& pair : juce::StringArray::fromTokens (text, " ", {}))
        if (pair.containsChar (','))
            out.push_back ({ juce::jlimit (0.0f, 1.0f, pair.upToFirstOccurrenceOf (",", false, false).getFloatValue()),
                             juce::jlimit (-1.0f, 1.0f, pair.fromFirstOccurrenceOf (",", false, false).getFloatValue()) });
    return out;
}
juce::String textFrom (const std::vector<juce::Point<float>>& points)
{
    juce::StringArray parts;
    for (const auto& p : points)
        parts.add (juce::String (p.x, 4) + "," + juce::String (p.y, 4));
    return parts.joinIntoString (" ");
}

/** 프로그램 목록에 보일 이름과 손잡이 값 (own::Processor 가 맡는 부분) */
std::vector<own::Preset> presetTable()
{
    std::vector<own::Preset> out;
    for (const auto& p : factoryPresets())
    {
        own::Preset q;
        q.name = p.category + " / " + p.name;
        q.values = p.values;
        out.push_back (std::move (q));
    }
    if (out.empty())
        out.push_back ({ "init", {} });
    return out;
}
} // namespace

const std::vector<WavePreset>& factoryPresets()
{
    static const auto list = []
    {
        std::vector<WavePreset> out;
        juce::MemoryBlock text;
        assets::load ("sounds/wave.json", text);
        const auto root = juce::JSON::parse (text.toString());
        if (const auto* all = root["presets"].getArray())
            for (const auto& v : *all)
            {
                WavePreset p;
                p.name = v["name"].toString();
                p.category = v["category"].toString();
                if (const auto* k = v["k"].getDynamicObject())
                    for (const auto& [id, value] : k->getProperties())
                        p.values.push_back ({ id.toString(), (float) value });
                p.design.table = { v["a"].toString(), v["b"].toString() };
                for (auto& t : p.design.table)
                    if (t.isEmpty())
                        t = "basic";
                if (const auto* links = v["links"].getArray())
                    for (const auto& l : *links)
                        if (const auto target = paramFromId (l[1].toString()); target >= 0 && canMove (target))
                            p.design.links.push_back ({ sourceFromId (l[0].toString()), target, (float) l[2] });
                if (const auto* drawn = v["draw"].getDynamicObject())
                    for (const auto& [n, points] : drawn->getProperties())
                        if (const auto i = n.toString().getIntValue(); juce::isPositiveAndBelow (i - 1, 4))
                            p.design.points[(size_t) (i - 1)] = pointsFrom (points.toString());
                if (const auto* names = v["macros"].getArray())
                    for (int i = 0; i < juce::jmin (4, names->size()); ++i)
                        p.design.macros[(size_t) i] = (*names)[i].toString();
                out.push_back (std::move (p));
            }
        return out;
    }();
    return list;
}

int presetNamed (const char* utf8Name)
{
    const auto name = juce::String::fromUTF8 (utf8Name);
    const auto& all = factoryPresets();
    for (size_t i = 0; i < all.size(); ++i)
        if (all[i].name == name)
            return (int) i;
    return 0;
}

//==============================================================================
PulseWaveProcessor::PulseWaveProcessor() : own::Processor ("pulse-wave", "Pulse Wave", true, knobTable(), presetTable())
{
    for (int i = 0; i < numParams; ++i)
        patch_.range[(size_t) i] = { knobs()[(size_t) i].low, knobs()[(size_t) i].high, knobs()[(size_t) i].centre > 0.0f && knobs()[(size_t) i].low > 0.0f };
    setCurrentProgram (0);
}

void PulseWaveProcessor::prepareToPlay (double rate, int)
{
    rate_ = rate;
    engine_.prepare (rate);
}

void PulseWaveProcessor::presetChosen (int index)
{
    const auto& all = factoryPresets();
    apply (juce::isPositiveAndBelow (index, (int) all.size()) ? all[(size_t) index].design : Design());
}

void PulseWaveProcessor::apply (Design d)
{
    design_ = std::move (d);
    for (size_t o = 0; o < 2; ++o)
    {
        std::shared_ptr<const Table> t;
        if (design_.table[o] == "own" && design_.own[o] != nullptr)
            t = TableStore::get().make (design_.own[o]->name, design_.own[o]->samples, design_.own[o]->cycle);
        else
            t = TableStore::get().find (design_.table[o].toStdString());
        tables_[o] = t != nullptr ? t : TableStore::get().find ("basic");
    }
    publish();
}

void PulseWaveProcessor::publish()
{
    auto live = std::make_shared<Live>();
    live->table = tables_;
    live->basic = TableStore::get().find ("basic");
    for (const auto& l : design_.links)
        if (l.source != off && live->numLinks < maxLinks)
            live->links[(size_t) live->numLinks++] = l;
    for (size_t i = 0; i < 4; ++i)
    {
        live->hasDrawn[i] = ! design_.points[i].empty();
        for (int k = 0; k <= 256; ++k)
            live->drawn[i][(size_t) k] = curve (design_.points[i], (float) k / 256.0f);
    }
    std::shared_ptr<Live> old; // 잠금 밖에서 지운다
    {
        const juce::SpinLock::ScopedLockType sl (lock_);
        old = std::exchange (next_, live);
        pending_ = true;
    }
    sendChangeMessage();
}

float PulseWaveProcessor::curve (const std::vector<juce::Point<float>>& p, float x)
{
    if (p.empty()) // 그리기 전: 세모
        return x < 0.25f ? 4.0f * x : x < 0.75f ? 2.0f - 4.0f * x : 4.0f * x - 4.0f;
    if (x <= p.front().x)
        return p.front().y;
    for (size_t i = 1; i < p.size(); ++i)
        if (x <= p[i].x)
        {
            const auto wide = p[i].x - p[i - 1].x;
            return wide < 1.0e-5f ? p[i].y : p[i - 1].y + (p[i].y - p[i - 1].y) * (x - p[i - 1].x) / wide;
        }
    return p.back().y;
}

//==============================================================================
void PulseWaveProcessor::handle (const juce::MidiMessage& m)
{
    if (m.isNoteOn())
        engine_.noteOn (m.getNoteNumber(), m.getFloatVelocity(), patch_);
    else if (m.isNoteOff())
        engine_.noteOff (m.getNoteNumber(), patch_);
    else if (m.isPitchWheel())
        engine_.setBend ((float) (m.getPitchWheelValue() - 8192) / 8192.0f);
    else if (m.isController())
    {
        if (m.getControllerNumber() == 1)
            engine_.setWheel ((float) m.getControllerValue() / 127.0f);
        else if (m.getControllerNumber() == 64)
            engine_.setSustain (m.getControllerValue() >= 64);
        else if (m.isAllNotesOff())
            engine_.releaseAll();
        else if (m.isAllSoundOff())
            engine_.stopAll();
    }
    else if (m.isChannelPressure())
        engine_.setPressure ((float) m.getChannelPressureValue() / 127.0f);
    else if (m.isAftertouch())
        engine_.setNotePressure (m.getNoteNumber(), (float) m.getAfterTouchValue() / 127.0f);
}

void PulseWaveProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto n = buffer.getNumSamples();
    if (rate_ <= 0.0 || buffer.getNumChannels() < 2 || n == 0)
    {
        buffer.clear();
        return;
    }
    {
        // 새 묶음이 있으면 바꿔 끼운다 (옛것은 메시지 스레드가 지운다). 화면이 만지는 중이면 다음 블록에
        const BlockLock lock (lock_, isNonRealtime());
        if (lock.held() && pending_)
        {
            std::swap (live_, next_);
            pending_ = false;
        }
    }
    if (live_ == nullptr)
    {
        buffer.clear();
        return;
    }
    for (int i = 0; i < numParams; ++i)
        patch_.v[(size_t) i] = get (i);
    patch_.table[0] = live_->table[0].get();
    patch_.table[1] = live_->table[1].get();
    patch_.basic = live_->basic.get();
    patch_.links = live_->links;
    patch_.numLinks = live_->numLinks;
    for (size_t i = 0; i < 4; ++i)
        patch_.drawn[i] = live_->drawn[i].data();
    patch_.bpm = 120.0f;
    patch_.beat = -1.0;
    if (auto* head = getPlayHead())
        if (const auto at = head->getPosition())
        {
            patch_.bpm = (float) at->getBpm().orFallback (120.0);
            if (at->getIsPlaying())
                patch_.beat = at->getPpqPosition().orFallback (-1.0);
        }

    auto* l = buffer.getWritePointer (0);
    auto* r = buffer.getWritePointer (1);
    int done = 0;
    for (const auto meta : midi)
    {
        const auto at = juce::jlimit (done, n, meta.samplePosition);
        if (at > done)
        {
            engine_.render (l + done, r + done, at - done, patch_, done);
            done = at;
        }
        handle (meta.getMessage());
    }
    if (done < n)
        engine_.render (l + done, r + done, n - done, patch_, done);
    midi.clear();
}

//==============================================================================
void PulseWaveProcessor::setTable (int osc, const juce::String& id)
{
    auto d = design_;
    d.table[(size_t) osc] = id;
    d.own[(size_t) osc] = nullptr;
    apply (std::move (d));
}

juce::String PulseWaveProcessor::tableName (int osc) const
{
    const auto& t = tables_[(size_t) osc];
    return t != nullptr ? juce::String::fromUTF8 (t->name.c_str()) : juce::String();
}

bool PulseWaveProcessor::importTable (int osc, const juce::File& file, juce::String& error)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples < 16)
    {
        error = juce::String::fromUTF8 ("소리 파일을 읽지 못했어요");
        return false;
    }
    // 한 주기의 길이: 2048 로 나누어떨어지면 그대로 이어 붙인 표, 짧으면 한 주기 전체, 그 밖의 긴 소리는 2048 씩 자른다
    const auto length = (int) juce::jmin ((juce::int64) 2048 * 256, reader->lengthInSamples);
    const auto cycle = length % 2048 == 0 || length > 4096 ? 2048 : length;
    const auto frames = length / cycle;
    constexpr int mostFrames = 64;
    juce::AudioBuffer<float> all (1, length);
    reader->read (&all, 0, length, 0, true, false);
    auto own = std::make_shared<Imported>();
    own->name = file.getFileNameWithoutExtension();
    own->cycle = cycle;
    const auto kept = juce::jmin (mostFrames, frames);
    for (int f = 0; f < kept; ++f)
    {
        const auto from = kept > 1 ? (int) ((juce::int64) f * (frames - 1) / (kept - 1)) : 0;
        const auto* s = all.getReadPointer (0, from * cycle);
        own->samples.insert (own->samples.end(), s, s + cycle);
    }
    auto d = design_;
    d.table[(size_t) osc] = "own";
    d.own[(size_t) osc] = own;
    apply (std::move (d));
    return true;
}

void PulseWaveProcessor::setLink (int source, int target, float amount)
{
    if (! canMove (target) || source <= off || source >= numSources)
        return;
    auto& links = design_.links;
    const auto at = std::find_if (links.begin(), links.end(), [&] (const Link& l) { return l.source == source && l.target == target; });
    amount = juce::jlimit (-1.0f, 1.0f, amount);
    if (std::abs (amount) < 0.0008f)
    {
        if (at == links.end())
            return;
        links.erase (at);
    }
    else if (at != links.end())
        at->amount = amount;
    else if ((int) links.size() < maxLinks)
        links.push_back ({ source, target, amount });
    publish();
}

float PulseWaveProcessor::linkAmount (int source, int target) const
{
    for (const auto& l : design_.links)
        if (l.source == source && l.target == target)
            return l.amount;
    return 0.0f;
}

void PulseWaveProcessor::clearLinksOf (int target)
{
    const auto before = design_.links.size();
    std::erase_if (design_.links, [target] (const Link& l) { return l.target == target; });
    if (design_.links.size() != before)
        publish();
}

void PulseWaveProcessor::setPoints (int lfo, std::vector<juce::Point<float>> points)
{
    design_.points[(size_t) lfo] = std::move (points);
    publish();
}

//==============================================================================
juce::String packed (const std::vector<float>& samples)
{
    juce::MemoryOutputStream out;
    {
        juce::GZIPCompressorOutputStream zip (out, 9);
        for (auto v : samples)
            zip.writeShort ((short) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, v) * 32767.0f));
    }
    return juce::Base64::toBase64 (out.getData(), out.getDataSize());
}

void PulseWaveProcessor::saveMore (juce::XmlElement& xml)
{
    for (int o = 0; o < 2; ++o)
    {
        auto* t = xml.createNewChildElement ("Table");
        t->setAttribute ("osc", o);
        t->setAttribute ("id", design_.table[(size_t) o]);
        if (const auto& own = design_.own[(size_t) o]; own != nullptr && design_.table[(size_t) o] == "own")
        {
            t->setAttribute ("name", own->name);
            t->setAttribute ("cycle", own->cycle);
            t->setAttribute ("data", packed (own->samples));
        }
    }
    for (const auto& l : design_.links)
    {
        auto* e = xml.createNewChildElement ("Link");
        e->setAttribute ("from", sourceId (l.source));
        e->setAttribute ("to", knobs()[(size_t) l.target].id);
        e->setAttribute ("amount", (double) l.amount);
    }
    for (int i = 0; i < 4; ++i)
    {
        if (! design_.points[(size_t) i].empty())
        {
            auto* e = xml.createNewChildElement ("Draw");
            e->setAttribute ("lfo", i);
            e->setAttribute ("points", textFrom (design_.points[(size_t) i]));
        }
        if (design_.macros[(size_t) i].isNotEmpty())
            xml.setAttribute ("macro" + juce::String (i + 1), design_.macros[(size_t) i]);
    }
}

void PulseWaveProcessor::loadMore (const juce::XmlElement& xml)
{
    Design d;
    for (const auto* e : xml.getChildIterator())
    {
        if (e->hasTagName ("Table"))
        {
            const auto o = (size_t) juce::jlimit (0, 1, e->getIntAttribute ("osc"));
            d.table[o] = e->getStringAttribute ("id", "basic");
            if (d.table[o] == "own")
            {
                auto own = std::make_shared<Imported>();
                own->name = e->getStringAttribute ("name");
                own->cycle = juce::jlimit (8, 4096, e->getIntAttribute ("cycle", 2048));
                juce::MemoryOutputStream raw;
                if (juce::Base64::convertFromBase64 (raw, e->getStringAttribute ("data")))
                {
                    juce::MemoryInputStream in (raw.getData(), raw.getDataSize(), false);
                    juce::GZIPDecompressorInputStream unzip (in);
                    juce::MemoryBlock data;
                    unzip.readIntoMemoryBlock (data, (ssize_t) (4096 * 256 * sizeof (short)));
                    const auto* s = static_cast<const short*> (data.getData());
                    for (size_t i = 0; i < data.getSize() / sizeof (short); ++i)
                        own->samples.push_back ((float) (short) juce::ByteOrder::swapIfBigEndian ((juce::uint16) s[i]) / 32767.0f);
                }
                d.own[o] = own;
            }
        }
        else if (e->hasTagName ("Link"))
        {
            const auto to = paramFromId (e->getStringAttribute ("to"));
            const auto from = sourceFromId (e->getStringAttribute ("from"));
            if (to >= 0 && canMove (to) && from != off)
                d.links.push_back ({ from, to, (float) e->getDoubleAttribute ("amount") });
        }
        else if (e->hasTagName ("Draw"))
            d.points[(size_t) juce::jlimit (0, 3, e->getIntAttribute ("lfo"))] = pointsFrom (e->getStringAttribute ("points"));
    }
    for (int i = 0; i < 4; ++i)
        d.macros[(size_t) i] = xml.getStringAttribute ("macro" + juce::String (i + 1));
    apply (std::move (d));
}

} // namespace pd::wave
