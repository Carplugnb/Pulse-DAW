#include "SpliceCatalog.h"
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

juce::String findDownloadUrl (const juce::String& text, const juce::var& structured)
{
    for (const auto* name : { "url", "download_url", "downloadUrl", "presigned_url" })
        if (const auto u = structured[name].toString(); u.startsWith ("http"))
            return u;
    // 글 속의 주소: 소리 소개 페이지와 요금제 안내는 파일이 아니다
    for (auto word : juce::StringArray::fromTokens (text, " \t\r\n<>\"'`|", {}))
    {
        word = word.fromFirstOccurrenceOf ("](", false, false).isNotEmpty() ? word.fromFirstOccurrenceOf ("](", false, false) : word;
        word = word.fromFirstOccurrenceOf ("http", true, false).trimCharactersAtEnd (").,*");
        if ((word.startsWith ("https://") || word.startsWith ("http://127.0.0.1:")) && ! word.startsWith ("https://splice.com/") && ! word.startsWith ("https://www.splice.com/")
            && ! word.startsWith ("https://support.splice.com/"))
            return word;
    }
    return {};
}

static juce::var argumentsFor (const Query& q)
{
    auto* o = new juce::DynamicObject();
    const juce::var v (o);
    if (q.bpm > 0)
    {
        o->setProperty ("bpm_min", (int) std::floor (q.bpm * 0.96));
        o->setProperty ("bpm_max", (int) std::ceil (q.bpm * 1.04));
    }
    if (q.type != Query::Type::any)
        o->setProperty ("type", q.type == Query::Type::loop ? "loop" : "oneshot");
    if (q.similarTo.isNotEmpty())
        o->setProperty ("asset_uuid", q.similarTo);
    else if (q.fitsWith.isNotEmpty())
    {
        juce::Array<juce::var> seeds { q.fitsWith };
        o->setProperty ("seed_asset_uuids", seeds);
        if (q.text.isNotEmpty())
            o->setProperty ("query", q.text);
    }
    else
    {
        o->setProperty ("query", q.text);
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

/** 서버의 영어 안내 가운데 자주 만나는 것은 우리말로. */
static juce::String friendly (const juce::String& error)
{
    if (error.containsIgnoreCase ("have no key"))
        return u8 ("드럼에는 음이 없어서 어울리는 소리를 찾을 수 없어요. 코드나 베이스 소리에서 찾아 보세요");
    for (const auto* lack : { "enough credit", "insufficient credit", "out of credit", "no credit", "not have credit", "credits remaining" })
        if (error.containsIgnoreCase (lack))
            return u8 ("Splice 크레딧이 모자라요");
    if (error.containsIgnoreCase ("subscription") || error.containsIgnoreCase ("subscribe") || error.containsIgnoreCase ("paid plan"))
        return u8 ("소리를 받으려면 Splice 구독이 필요해요");
    return error;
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

void Catalog::connect()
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
    run ([this, redirects]
    {
        juce::String error;
        const auto address = account_.begin (redirects, error);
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
        post ([this] { if (onChanged) onChanged (u8 ("Splice 연결을 끊었어요")); });
    });
}

void Catalog::search (const Query& q, std::function<void (Results)> done)
{
    const auto number = ++searches_;
    const juce::String tool = q.similarTo.isNotEmpty() ? "find_similar_sounds" : q.fitsWith.isNotEmpty() ? "find_compatible_sounds" : "describe_a_sound";
    run ([this, number, tool, arguments = argumentsFor (q), done = std::move (done)]
    {
        const auto answer = client_.call (tool, arguments);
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

juce::File Catalog::existing (const Sound& s, const juce::File& folder)
{
    const auto f = folder.getChildFile (juce::File::createLegalFileName (s.name));
    return s.name.isNotEmpty() && f.existsAsFile() && f.getSize() > 44 ? f : juce::File();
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
        juce::File file;
        if (error.isEmpty())
        {
            const auto address = findDownloadUrl (answer.text, answer.structured);
            if (address.isEmpty())
                error = answer.text.isNotEmpty() ? friendly (answer.text) : u8 ("받을 주소를 얻지 못했어요");
            else
            {
                folder.createDirectory();
                const auto target = folder.getChildFile (juce::File::createLegalFileName (s.name));
                const juce::TemporaryFile temp (target);
                const auto [status, got] = net::download (address, temp.getFile(), &canceller_);
                if (got > 44 && temp.overwriteTargetFileWithTemporary())
                    file = target;
                else
                    error = u8 ("파일을 받지 못했어요. 다시 받아도 크레딧은 더 들지 않아요") + (status >= 400 ? " (HTTP " + juce::String (status) + ")" : juce::String());
            }
        }
        post ([this, s, file, error, done]
        {
            downloading_.removeString (s.uuid);
            done (file, error);
        });
    });
}

} // namespace pd::splice
