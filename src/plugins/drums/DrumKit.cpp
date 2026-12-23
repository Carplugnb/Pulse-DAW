#include "DrumKit.h"
#include "../../engine/AppAssets.h"

namespace pd::drums
{

namespace
{
constexpr const char* partNames[DrumKit::numParts] = { "close", "over", "room" };

/** 킷을 푸는 일꾼들과, 지금 쓰이고 있는 킷 목록 (아무도 안 쓰면 메모리에서 사라진다). */
struct Shelf
{
    juce::CriticalSection lock;
    std::map<juce::String, std::weak_ptr<DrumKit>> kits;
    juce::ThreadPool pool { juce::ThreadPoolOptions{}.withThreadName ("Drum kits").withNumberOfThreads (2) };

    ~Shelf() { pool.removeAllJobs (true, 5000); }
};
Shelf& shelf()
{
    static Shelf s;
    return s;
}
} // namespace

std::shared_ptr<DrumKit> DrumKit::readIndex (const juce::String& id)
{
    juce::MemoryBlock text;
    if (! assets::load ("sounds/drums/" + id + "/kit.json", text))
        return {};
    const auto json = juce::JSON::parse (text.toString());
    const auto* pads = json["pads"].getArray();
    if (pads == nullptr)
        return {};

    auto kit = std::make_shared<DrumKit>();
    kit->id = id;
    kit->name = json["name"].toString();
    kit->credit = json["credit"].toString();
    kit->rate = juce::jlimit (8000.0, 192000.0, (double) json["rate"]);
    kit->padOf.fill (-1);
    static const char* keys[numParts] = { "c", "o", "r" };
    for (const auto& p : *pads)
    {
        Pad pad;
        pad.note = juce::jlimit (0, 127, (int) p["note"]);
        pad.name = p["name"].toString();
        pad.choke = (int) p["choke"];
        pad.ring = (bool) p["ring"];
        pad.pan = juce::jlimit (-1.0f, 1.0f, (float) (double) p["pan"]);
        if (const auto* layers = p["layers"].getArray())
            for (const auto& l : *layers)
            {
                Layer layer;
                layer.upTo = juce::jlimit (0, 127, (int) l["to"]);
                layer.first = (int) kit->hits.size();
                if (const auto* hits = l["hits"].getArray())
                    for (const auto& h : *hits)
                    {
                        Hit hit;
                        for (int i = 0; i < numParts; ++i)
                            if (const auto* a = h[juce::Identifier (keys[i])].getArray(); a != nullptr && a->size() == 3)
                            {
                                auto& s = hit.part[(size_t) i];
                                s.start = juce::jmax (0, (int) a->getReference (0));
                                s.length = juce::jmax (0, (int) a->getReference (1));
                                s.gain = (float) (double) a->getReference (2);
                                kit->frames[(size_t) i] = juce::jmax (kit->frames[(size_t) i], s.start + s.length);
                            }
                        kit->hits.push_back (hit);
                    }
                layer.count = (int) kit->hits.size() - layer.first;
                if (layer.count > 0)
                    pad.layers.push_back (layer);
            }
        if (pad.layers.empty())
            continue;
        pad.layers.back().upTo = 127;
        kit->padOf[(size_t) pad.note] = (juce::int16) kit->pads.size();
        kit->pads.push_back (std::move (pad));
    }
    if (kit->pads.empty())
        return {};
    return kit;
}

bool DrumKit::decodePart (int part, const std::function<bool()>& keep)
{
    const auto i = (size_t) part;
    if (frames[i] == 0)
        return true;
    auto data = std::make_unique<juce::MemoryBlock>();
    if (! assets::load ("sounds/drums/" + id + "/" + partNames[part] + ".ogg", *data))
        return false;

    juce::OggVorbisAudioFormat ogg;
    std::unique_ptr<juce::AudioFormatReader> reader (ogg.createReaderFor (new juce::MemoryInputStream (*data, false), true));
    const auto ch = channels[part];
    if (reader == nullptr || (int) reader->numChannels != ch || reader->lengthInSamples < frames[i])
        return false;

    pcm[i].malloc ((size_t) frames[i] * (size_t) ch);
    if (pcm[i] == nullptr)
        return false;
    constexpr int step = 8192;
    juce::AudioBuffer<float> block (2, step);
    for (int at = 0; at < frames[i]; at += step)
    {
        if (keep != nullptr && ! keep())
            return false;
        const auto n = juce::jmin (step, frames[i] - at);
        if (! reader->read (&block, 0, n, at, true, ch > 1))
            return false;
        auto* out = pcm[i] + (size_t) at * (size_t) ch;
        for (int c = 0; c < ch; ++c)
        {
            const auto* in = block.getReadPointer (c);
            for (int s = 0; s < n; ++s)
                out[s * ch + c] = (juce::int16) juce::roundToInt (juce::jlimit (-1.0f, 1.0f, in[s]) * 32767.0f);
        }
        ready[i].store (at + n, std::memory_order_release);
    }
    return true;
}

std::shared_ptr<const DrumKit> DrumKit::get (const juce::String& id)
{
    auto& s = shelf();
    const juce::ScopedLock sl (s.lock);
    if (auto existing = s.kits[id].lock())
        return existing;
    auto kit = readIndex (id);
    if (kit == nullptr)
        return {};
    s.kits[id] = kit;
    // 갈래마다 따로 푼다 (코어 둘). 아무도 안 쓰게 되면 (약한 참조가 끊기면) 바로 멈춘다
    for (int p = 0; p < numParts; ++p)
        s.pool.addJob ([weak = std::weak_ptr<DrumKit> (kit), p]
        {
            if (auto k = weak.lock())
            {
                auto* raw = k.get();
                k->decodePart (p, [raw, &k] { return k.use_count() > 1 || raw == nullptr; });
                if (raw->ready[(size_t) p].load() < raw->frames[(size_t) p] && k.use_count() > 1)
                    raw->ready[(size_t) p].store (std::numeric_limits<int>::max(), std::memory_order_release); // 못 읽은 갈래: 기다리지 않게
            }
        });
    return kit;
}

bool DrumKit::waitUntilComplete (int timeoutMs) const
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! complete())
    {
        if (juce::Time::getMillisecondCounter() > until)
            return false;
        juce::Thread::sleep (2);
    }
    return true;
}

} // namespace pd::drums
