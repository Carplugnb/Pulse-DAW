#include "SpliceCatalog.h"
#include "../engine/SampleLibrary.h"
#include <juce_events/juce_events.h>

namespace pd::splice
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

juce::String keyFromServer (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (t.isEmpty() || ! juce::String ("abcdefg").containsChar (t[0]))
        return {};
    auto root = juce::String::charToString (t[0]).toUpperCase();
    if (t[1] == '#' || t[1] == 'b')
        root << juce::String::charToString (t[1]);
    return root + (t.contains ("minor") ? "m" : "");
}

Results parseResults (const juce::String& text)
{
    Results r;
    for (const auto& raw : juce::StringArray::fromLines (text))
    {
        const auto line = raw.trim();
        const auto bold = [&line] (const char* name) -> juce::String
        {
            const auto head = juce::String ("**") + name + ":**";
            return line.startsWith (head) ? line.fromFirstOccurrenceOf (head, false, false).trim() : juce::String();
        };
        if (line.startsWith ("### "))
        {
            r.sounds.push_back ({});
            r.sounds.back().name = line.fromFirstOccurrenceOf (". ", false, false).trim();
        }
        else if (line.startsWith ("Showing ") && line.contains (" of "))
            r.total = line.fromFirstOccurrenceOf (" of ", false, false).retainCharacters ("0123456789").getIntValue();
        else if (line.startsWithIgnoreCase ("More results are available"))
            r.more = true;
        else if (! r.sounds.empty())
        {
            auto& s = r.sounds.back();
            if (line.startsWith ("BPM:") || line.startsWith ("Key:") || line.startsWith ("Duration:") || line.startsWith ("Type:"))
            {
                for (const auto& part : juce::StringArray::fromTokens (line, "|", {}))
                {
                    const auto name = part.upToFirstOccurrenceOf (":", false, false).trim();
                    const auto value = part.fromFirstOccurrenceOf (":", false, false).trim();
                    if (name == "BPM")           s.bpm = value.getDoubleValue();
                    else if (name == "Key")      s.key = keyFromServer (value);
                    else if (name == "Duration") s.seconds = value.getDoubleValue();
                    else if (name == "Type")     s.loop = value.equalsIgnoreCase ("loop");
                }
            }
            else if (line.startsWith ("**Fits when pitched "))
                s.semitones = line.fromFirstOccurrenceOf ("pitched ", false, false).trimCharactersAtStart ("+").getIntValue();
            else if (const auto pack = bold ("Pack"); pack.isNotEmpty())
                s.pack = pack;
            else if (const auto tags = bold ("Tags"); tags.isNotEmpty())
                s.tags = juce::StringArray::fromTokens (tags, ",", {});
            else if (const auto link = bold ("Link"); link.startsWith ("https://"))
                s.link = link;
            else if (const auto uuid = bold ("Asset UUID"); uuid.isNotEmpty())
                s.uuid = uuid;
        }
    }
    for (auto& s : r.sounds)
        s.tags.trim();
    r.sounds.erase (std::remove_if (r.sounds.begin(), r.sounds.end(), [] (const Sound& s) { return s.uuid.isEmpty() || s.name.isEmpty(); }), r.sounds.end());
    r.total = juce::jmax (r.total, (int) r.sounds.size());
    return r;
}

/** 파일을 내려 주는 주소인지. 소리 소개 페이지와 요금제 안내는 파일이 아니다. */
static bool isFileAddress (const juce::String& address)
{
    if (! address.startsWith ("https://") && ! address.startsWith ("http://127.0.0.1:"))
        return false;
    for (const auto* page : { "https://splice.com/", "https://www.splice.com/", "https://support.splice.com/" })
        if (address.startsWith (page))
            return false;
    return true;
}

/** JSON 안 어디에 있든, 이름에 url 이나 link 가 든 첫 파일 주소. */
static juce::String findFileAddress (const juce::var& v)
{
    if (auto* list = v.getArray())
    {
        for (const auto& item : *list)
            if (const auto found = findFileAddress (item); found.isNotEmpty())
                return found;
    }
    else if (auto* o = v.getDynamicObject())
    {
        for (const auto& [name, value] : o->getProperties())
        {
            if (value.isObject() || value.isArray())
            {
                if (const auto found = findFileAddress (value); found.isNotEmpty())
                    return found;
            }
            else if ((name.toString().containsIgnoreCase ("url") || name.toString().containsIgnoreCase ("link")) && isFileAddress (value.toString()))
                return value.toString();
        }
    }
    return {};
}

juce::String findDownloadUrl (const juce::String& text, const juce::var& structured)
{
    for (const auto& json : { structured, juce::JSON::parse (text) })
        if (const auto found = findFileAddress (json); found.isNotEmpty())
            return found;
    for (auto word : juce::StringArray::fromTokens (text, " \t\r\n<>\"'`|", {}))
    {
        word = word.fromFirstOccurrenceOf ("](", false, false).isNotEmpty() ? word.fromFirstOccurrenceOf ("](", false, false) : word;
        word = word.fromFirstOccurrenceOf ("http", true, false).trimCharactersAtEnd (").,*");
        if (isFileAddress (word))
            return word;
    }
    return {};
}

juce::String searchWords (const juce::String& text)
{
    static const std::map<juce::String, const char*> known = []
    {
        std::map<juce::String, const char*> m;
        for (const auto& [ours, theirs] : std::initializer_list<std::pair<const char*, const char*>> {
                 { "드럼", "drums" }, { "킥", "kicks" }, { "스네어", "snares" }, { "클랩", "claps" }, { "하이햇", "hats" }, { "심벌", "cymbals" }, { "크래시", "crash" },
                 { "퍼커션", "percussion" }, { "셰이커", "shakers" }, { "쉐이커", "shakers" }, { "루프", "loop" }, { "베이스", "bass" }, { "코드", "chords" }, { "화음", "chords" },
                 { "피아노", "piano" }, { "건반", "keys" }, { "로즈", "rhodes" }, { "오르간", "organ" }, { "기타", "guitar" }, { "일렉기타", "electric guitar" }, { "통기타", "acoustic guitar" },
                 { "신스", "synth" }, { "신디", "synth" }, { "리드", "leads" }, { "패드", "pads" }, { "플럭", "plucks" }, { "아르페지오", "arpeggio" }, { "벨", "bells" },
                 { "스트링", "strings" }, { "현악", "strings" }, { "바이올린", "violin" }, { "첼로", "cello" }, { "브라스", "brass" }, { "트럼펫", "trumpet" }, { "색소폰", "saxophone" }, { "플루트", "flute" },
                 { "보컬", "vocals" }, { "목소리", "vocals" }, { "랩", "rap" }, { "효과음", "fx" }, { "라이저", "risers" }, { "임팩트", "impacts" }, { "멜로디", "melody" },
                 { "하우스", "house" }, { "테크노", "techno" }, { "트랩", "trap" }, { "힙합", "hip hop" }, { "개러지", "uk garage" }, { "디스코", "disco" }, { "재즈", "jazz" } })
            m.emplace (u8 (ours), theirs);
        return m;
    }();
    auto words = juce::StringArray::fromTokens (text, " ", {});
    for (auto& w : words)
        if (const auto it = known.find (w); it != known.end())
            w = it->second;
    return words.joinIntoString (" ");
}

static juce::var argumentsFor (const Query& q)
{
    auto* o = new juce::DynamicObject();
    const juce::var v (o);
    if (q.bpm > 0 && q.type != Query::Type::oneShot) // 원샷에는 템포가 없다: 걸면 거의 다 빠진다
    {
        o->setProperty ("bpm_min", (int) std::floor (q.bpm * 0.96));
        o->setProperty ("bpm_max", (int) std::ceil (q.bpm * 1.04));
    }
    if (q.type != Query::Type::any)
        o->setProperty ("type", q.type == Query::Type::loop ? "loop" : "oneshot");
    if (q.similarTo.isNotEmpty())
        o->setProperty ("asset_uuid", q.similarTo);
    else if (! q.fitsWith.isEmpty())
    {
        juce::Array<juce::var> seeds, pitch;
        for (int i = 0; i < juce::jmin (16, q.fitsWith.size()); ++i)
        {
            seeds.add (q.fitsWith[i]);
            pitch.add (q.fitsPitch[i]);
        }
        o->setProperty ("seed_asset_uuids", seeds);
        if (std::any_of (q.fitsPitch.begin(), q.fitsPitch.end(), [] (int p) { return p != 0; }))
            o->setProperty ("seed_pitch_offsets", pitch);
    }
    else
    {
        o->setProperty ("query", searchWords (q.text));
        if (q.key.isNotEmpty())
        {
            o->setProperty ("key", q.key);
            o->setProperty ("scale", q.minor ? "minor" : "major");
        }
        if (q.page > 1)
            o->setProperty ("page", q.page);
    }
    return v;
}

/** 어울리는 소리 찾기: 고른 소리 가운데 하나라도 분석 자료가 없으면 서버가 통째로 거절한다. */
static bool lacksData (const juce::String& error) { return error.containsIgnoreCase ("no compatibility data"); }

/** 서버의 영어 안내 가운데 자주 만나는 것은 우리말로. */
static juce::String friendly (const juce::String& error)
{
    if (error.containsIgnoreCase ("have no key"))
        return u8 ("드럼에는 음이 없어서 어울리는 소리를 찾을 수 없어요. 코드나 베이스 소리에서 찾아 보세요");
    if (lacksData (error))
        return u8 ("이 소리는 Splice에 어울림 정보가 아직 없어요. 다른 소리에서 찾아 보세요");
    for (const auto* lack : { "enough credit", "insufficient credit", "out of credit", "no credit", "not have credit", "credits remaining" })
        if (error.containsIgnoreCase (lack))
            return u8 ("Splice 크레딧이 모자라요");
    if (error.containsIgnoreCase ("subscription") || error.containsIgnoreCase ("subscribe") || error.containsIgnoreCase ("paid plan"))
        return u8 ("소리를 받으려면 Splice 구독이 필요해요");
    return error;
}

//==============================================================================
Received::Received (juce::File folder) : folder_ (std::move (folder))
{
    if (folder_ == juce::File())
        return;
    if (const auto v = juce::JSON::parse (folder_.getChildFile (".splice.json").loadFileAsString()); auto* list = v.getArray())
        for (const auto& e : *list)
            entries_.push_back ({ e["uuid"].toString(), e["file"].toString(), e["key"].toString(), (double) e["bpm"] });
}

const Received::Entry* Received::entryFor (const juce::String& fileName) const
{
    const auto it = std::find_if (entries_.rbegin(), entries_.rend(), [&] (const Entry& e) { return e.file == fileName; });
    return it != entries_.rend() ? &*it : nullptr;
}

juce::File Received::find (const Sound& s) const
{
    const auto whole = [this] (const juce::String& name)
    {
        const auto f = folder_.getChildFile (name);
        return name.isNotEmpty() && f.existsAsFile() && f.getSize() > 44 ? f : juce::File();
    };
    for (const auto& e : entries_)
        if (e.uuid == s.uuid)
            if (const auto f = whole (e.file); f != juce::File())
                return f;
    const auto name = samples::legalFileName (s.name);
    return entryFor (name) == nullptr ? whole (name) : juce::File();
}

juce::File Received::place (const Sound& s) const
{
    const auto f = folder_.getChildFile (samples::legalFileName (s.name));
    return f.exists() ? folder_.getNonexistentChildFile (f.getFileNameWithoutExtension(), f.getFileExtension(), true) : f; // "Am(2)": "Am2" 면 키를 못 읽는다
}

void Received::add (const Sound& s, const juce::File& f)
{
    const auto name = f.getFileName();
    entries_.erase (std::remove_if (entries_.begin(), entries_.end(), [&] (const Entry& e) { return e.uuid == s.uuid || e.file == name; }), entries_.end());
    entries_.push_back ({ s.uuid, name, s.key, s.loop ? s.bpm : 0.0 });
    juce::Array<juce::var> list;
    for (const auto& e : entries_)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("uuid", e.uuid);
        o->setProperty ("file", e.file);
        o->setProperty ("key", e.key);
        o->setProperty ("bpm", e.bpm);
        list.add (juce::var (o));
    }
    folder_.getChildFile (".splice.json").replaceWithText (juce::JSON::toString (list, true));
}

//==============================================================================
Catalog::Catalog (juce::File accountFile, juce::String address)
    : account_ (address, std::move (accountFile), &canceller_), client_ (address, account_, &canceller_)
{
}

Catalog::~Catalog()
{
    *alive_ = false;
    canceller_.cancel(); // 기다리던 요청은 바로 끝난다
    listener_.reset();
    pool_.removeAllJobs (true, 10000);
}

void Catalog::run (std::function<void()> work) { pool_.addJob (std::move (work)); }

void Catalog::post (std::function<void()> f)
{
    juce::MessageManager::callAsync ([alive = alive_, f = std::move (f)]
    {
        if (*alive)
            f();
    });
}

bool Catalog::isConnected() const { return account_.isConnected(); }

void Catalog::connect (bool fresh)
{
    juce::StringArray redirects;
   #if JUCE_ANDROID
    redirects.add (appRedirect);
   #endif
    if (listener_ == nullptr)
    {
        listener_ = std::make_unique<net::LoopbackListener>();
        listener_->onRedirect = [this] (const juce::String& address) { post ([this, address] { handleRedirect (address); }); };
    }
    if (const auto here = listener_->address(); here.isNotEmpty())
        redirects.add (here);
    run ([this, redirects, fresh]
    {
        juce::String error;
        const auto address = account_.begin (redirects, error, fresh);
        post ([this, address, error]
        {
            if (address.isEmpty())
            {
                if (onChanged)
                    onChanged (error);
            }
            else if (onUrl)
                onUrl (address);
        });
    });
}

bool Catalog::handleRedirect (const juce::String& address)
{
    if (! address.startsWith (appRedirect) && (listener_ == nullptr || ! address.startsWith (listener_->address())))
        return false;
    run ([this, address]
    {
        juce::String error;
        const auto ok = account_.finish (address, error);
        client_.reset();
        post ([this, ok, error]
        {
            if (ok)
                listener_.reset(); // 쓸 일이 끝났다
            if (onChanged)
                onChanged (ok ? u8 ("Splice에 연결했어요") : error);
        });
    });
    return true;
}

void Catalog::disconnect()
{
    run ([this]
    {
        account_.forget();
        client_.reset();
        post ([this] { if (onChanged) onChanged (u8 ("Splice 연결을 끊었어요")); });
    });
}

void Catalog::search (const Query& q, std::function<void (Results)> done)
{
    const auto number = ++searches_;
    const juce::String tool = q.similarTo.isNotEmpty() ? "find_similar_sounds" : ! q.fitsWith.isEmpty() ? "find_compatible_sounds" : "describe_a_sound";
    run ([this, number, tool, q, done = std::move (done)]
    {
        auto answer = client_.call (tool, argumentsFor (q));
        // 여럿 가운데 자료가 없는 소리가 섞여 있으면 하나씩 해 본다
        for (int i = 0; lacksData (answer.error) && q.fitsWith.size() > 1 && i < juce::jmin (6, q.fitsWith.size()); ++i)
        {
            auto one = q;
            one.fitsWith = juce::StringArray (q.fitsWith[i]);
            one.fitsPitch = { q.fitsPitch[i] };
            answer = client_.call (tool, argumentsFor (one));
        }
        auto results = answer.ok() ? parseResults (answer.text) : Results();
        results.error = friendly (answer.error);
        results.signInAgain = answer.signInAgain;
        post ([this, number, results, done]
        {
            if (number == searches_)
                done (results);
            if (results.signInAgain && onChanged)
                onChanged ({});
        });
    });
}

Received& Catalog::received (const juce::File& folder)
{
    if (received_.folder() != folder)
        received_ = Received (folder);
    return received_;
}

void Catalog::download (const Sound& s, const juce::File& folder, std::function<void (juce::File, juce::String)> done)
{
    if (const auto f = existing (s, folder); f != juce::File())
        return done (f, {});
    if (downloading_.contains (s.uuid))
        return;
    downloading_.add (s.uuid);
    run ([this, s, folder, done = std::move (done)]
    {
        auto* o = new juce::DynamicObject();
        const juce::var arguments (o);
        o->setProperty ("asset_uuid", s.uuid);
        const auto answer = client_.call ("download_asset", arguments);
        auto error = friendly (answer.error);
        const auto part = folder.getChildFile (juce::File::createLegalFileName (".splice-" + s.uuid + ".part"));
        if (error.isEmpty())
        {
            const auto address = findDownloadUrl (answer.text, answer.structured);
            if (address.isEmpty())
                error = answer.text.isNotEmpty() ? friendly (answer.text) : u8 ("받을 주소를 얻지 못했어요");
            else
            {
                folder.createDirectory();
                if (const auto [status, got] = net::download (address, part, &canceller_); got <= 44)
                    error = u8 ("파일을 받지 못했어요. 다시 받아도 크레딧은 더 들지 않아요") + (status >= 400 ? " (HTTP " + juce::String (status) + ")" : juce::String());
            }
        }
        if (error.isNotEmpty())
            part.deleteFile();
        post ([this, s, folder, part, error, done, signInAgain = answer.signInAgain]
        {
            downloading_.removeString (s.uuid);
            if (error.isNotEmpty())
            {
                done ({}, error);
                if (signInAgain && onChanged)
                    onChanged ({});
                return;
            }
            auto& book = received (folder);
            const auto target = book.place (s);
            if (! part.moveFileTo (target))
            {
                part.deleteFile();
                done ({}, u8 ("받은 파일을 저장하지 못했어요. 남은 공간을 확인해 주세요"));
                return;
            }
            book.add (s, target);
            done (target, {});
        });
    });
}

} // namespace pd::splice
