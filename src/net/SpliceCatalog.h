#pragma once
#include "../Edition.h"
#include "Mcp.h"
#include <map>
#include <vector>

/** Splice 의 공식 연결(https://mcp.splice.com/mcp)로 소리를 찾고 받는다.
    검색은 무료이고, 처음 받는 소리는 사용자의 크레딧을 하나 쓴다 (다시 받는 것은 무료). 소리 미리듣기는 이 연결에 없어서 Splice 페이지에서 듣는다. */
namespace pd::splice
{

struct Sound
{
    juce::String uuid, name;      // name 은 확장자까지
    juce::String key;             // 우리 표기: "Am", "C#", 모르면 빈 글
    juce::String pack, link;
    juce::StringArray tags;
    double bpm = 0, seconds = 0;
    bool loop = false;
    int semitones = 0;            // 어울리는 소리 찾기: 이만큼 올리거나 내리면 맞는다
    bool operator== (const Sound& o) const { return uuid == o.uuid; }
};

struct Query
{
    enum class Type { any, loop, oneShot };
    juce::String text;
    double bpm = 0;               // 0 이면 상관없음. 이 템포의 ±4%
    juce::String key;             // "C" … "B" (올림표), 비면 상관없음
    bool minor = false;
    Type type = Type::any;
    juce::StringArray fitsWith;   // 이 소리들에 어울리는 것 (16개까지)
    juce::Array<int> fitsPitch;   // 그 소리들을 곡에서 옮겨 쓰고 있는 만큼 (반음, 같은 차례)
    juce::String similarTo;       // 이 소리와 비슷한 것
    int page = 1;
};

struct Results
{
    std::vector<Sound> sounds;
    int total = 0;
    bool more = false;
    juce::String error;
    bool signInAgain = false;
};

/** 받은 소리의 장부 (소리 폴더 안의 .splice.json): 이 파일이 Splice 의 어느 소리인지, 템포와 키가 무엇인지.
    이름이 똑같은 다른 소리들이 있어서 이름만으로는 이미 받은 것인지 알 수 없다. 메시지 스레드에서만 쓴다. */
class Received
{
public:
    struct Entry
    {
        juce::String uuid, file, key;
        double bpm = 0;           // 루프가 아니면 0
    };
    explicit Received (juce::File folder);
    const juce::File& folder() const { return folder_; }
    /** 이미 받은 파일 (없으면 빈 File). 장부에 없는 파일은 이름이 같으면 그 소리로 본다 (웹 화면이나 Splice 앱에서 받은 것). */
    juce::File find (const Sound&) const;
    /** 새로 받은 파일이 들어갈 자리: 이름이 같은 다른 소리가 있으면 비켜선다. */
    juce::File place (const Sound&) const;
    void add (const Sound&, const juce::File&);
    /** 이 이름의 파일에 대해 적어 둔 것. 없으면 nullptr. */
    const Entry* entryFor (const juce::String& fileName) const;

private:
    juce::File folder_;
    std::vector<Entry> entries_;
};

/** 한국어 악기 이름을 서버가 아는 이름표로 ("코드" 만 적으면 엉뚱한 보컬이 나온다). 모르는 말은 그대로 둔다. */
juce::String searchWords (const juce::String&);
/** 서버가 준 글을 소리 목록으로. */
Results parseResults (const juce::String& text);
/** "a minor" → "Am", "c#" → "C#" */
juce::String keyFromServer (const juce::String&);
/** 받기 답에서 파일 주소. 없으면 빈 글. */
juce::String findDownloadUrl (const juce::String& text, const juce::var& structured);

/** 계정과 요청을 맡는다. 모든 답은 메시지 스레드로 온다. 없어지면 늦게 온 답은 버린다. */
class Catalog
{
public:
    static constexpr const char* serverAddress = "https://mcp.splice.com/mcp";
    /** 안드로이드에서 브라우저가 앱으로 돌아올 주소 (tools/gen_jucer.py 의 intent-filter 와 같아야 한다). */
    static constexpr const char* appRedirect = PULSE_APP_ID ":/splice";

    explicit Catalog (juce::File accountFile, juce::String address = serverAddress);
    ~Catalog();

    bool isConnected() const;
    /** 연결 시작. onUrl 로 브라우저에 열 주소가 온다 (앱이 연다). 다 되면 onChanged. fresh: 앱 등록부터 새로. */
    void connect (bool fresh = false);
    /** 브라우저가 돌려보낸 주소. 우리 것이면 true. */
    bool handleRedirect (const juce::String& address);
    void disconnect();

    /** 새 검색은 앞의 검색 답을 버린다. */
    void search (const Query&, std::function<void (Results)>);
    /** 크레딧을 쓸 수 있다: 부르기 전에 사용자가 누른 것이어야 한다. 이미 받은 파일이 있으면 그것을 돌려준다. */
    void download (const Sound&, const juce::File& folder, std::function<void (juce::File, juce::String error)>);
    /** 이 폴더의 장부. */
    Received& received (const juce::File& folder);
    /** 이미 받은 파일 (없으면 빈 File). */
    juce::File existing (const Sound& s, const juce::File& folder) { return received (folder).find (s); }
    bool isDownloading (const juce::String& uuid) const { return downloading_.contains (uuid); }

    std::function<void (const juce::String& address)> onUrl;
    /** 연결 상태가 바뀌었다. message 가 있으면 사람에게 보여 줄 말. */
    std::function<void (const juce::String& message)> onChanged;

private:
    void run (std::function<void()> work);
    void post (std::function<void()>);

    net::Canceller canceller_;
    net::Account account_;
    net::McpClient client_;
    std::unique_ptr<net::LoopbackListener> listener_;
    juce::ThreadPool pool_ { juce::ThreadPoolOptions().withThreadName ("Splice").withNumberOfThreads (1) };
    juce::StringArray downloading_;
    Received received_ { juce::File() };
    int searches_ = 0;
    std::shared_ptr<std::atomic<bool>> alive_ = std::make_shared<std::atomic<bool>> (true);
};

} // namespace pd::splice
