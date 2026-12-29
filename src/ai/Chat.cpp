#include "Chat.h"
#include "AiService.h"
#include "Json.h"
#include "../net/EventStream.h"
#include "../net/Secrets.h"
#include <mutex>

namespace pd::ai
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

juce::String Chat::instructions()
{
    return Tools::instructions() + R"(

Talking
- You are the assistant inside Pulse. The person types to you in a small panel beside their song, often on a phone, and watches the song change while you work.
- Answer in the language they write in, in a sentence or two of plain text. No headings, tables or code, and no lists unless they ask for options.
- Do what they ask with the tools, then say what is different now and where to hear it. Don't announce each step and don't repeat what the tools reported.
- When a detail is missing, decide as a good musician would and mention the choice. Ask only when the answer changes everything, and then one short question.
- Call several tools at once when they don't depend on each other. It is much faster for the person.
- Say something is done only when a tool said so. If something failed, say so plainly.
- The part between <pulse> and </pulse> at the start of their message is written by the app, not by them: the song as it is now, where the playhead is, and what they have selected. "This", "here" and "it" usually mean that.)";
}

//==============================================================================
/** 답 하나를 기다리는 일. 뒤의 스레드와 함께 쓴다 */
struct Chat::Run
{
    net::Stopper stopper;

    std::mutex lock;
    juce::String text, preparing; // 지금까지 온 것
    juce::int64 waitUntil = 0;    // 쉬었다 다시 물을 때 (0 = 쉬지 않는다)
    bool fresh = false;

    std::atomic<bool> over { false };
    Turn turn;                    // over 가 된 뒤에 메시지 스레드가 읽는다

    void show (const Turn& t)
    {
        const std::scoped_lock sl (lock);
        text = t.text;
        preparing = t.preparing;
        waitUntil = 0;
        fresh = true;
    }
    /** 쉰다. 그만두라고 하면 false */
    bool rest (int seconds)
    {
        const auto until = juce::Time::currentTimeMillis() + (juce::int64) seconds * 1000;
        {
            const std::scoped_lock sl (lock);
            text = preparing = {};
            waitUntil = until;
            fresh = true;
        }
        while (juce::Time::currentTimeMillis() < until && ! stopper.stopped())
            juce::Thread::sleep (50);
        show ({});
        return ! stopper.stopped();
    }

    static void think (const std::shared_ptr<Run>& run, const std::shared_ptr<Accounts::Locker>& locker, Who who, bool plan, Mind::Ask ask, const std::vector<Step>& past)
    {
        using Kind = Trouble::Kind;
        ask.past = &past;
        const auto mind = locker->mind (who);
        auto renewed = false, renew = false;
        for (int tries = 0;;)
        {
            Turn turn;
            ask.key = locker->secret (who, std::exchange (renew, false), turn.trouble, run->stopper);
            if (! turn.trouble)
            {
                net::EventStream events;
                events.onEvent = [&] (const juce::String& event, const juce::String& data)
                {
                    if (data == "[DONE]")
                        return;
                    mind->read (event, data, turn);
                    run->show (turn);
                };
                const auto reply = net::exchange (mind->ask (ask), run->stopper, [&] (const char* bytes, int n) { events.feed (bytes, n); });
                if (reply.ok())
                {
                    events.finish();
                    if (! turn.whole && ! turn.trouble)
                        turn.trouble = { Kind::offline }; // 오다가 끊겼다
                    else if (turn.whole && ! turn.trouble && turn.calls.empty() && turn.text.trim().isEmpty())
                        turn.trouble = { Kind::busy, "empty" }; // 아무 말도 없이 끝났다
                }
                else
                    turn.trouble = mind->trouble (reply);
            }

            const auto over = [&]
            {
                run->turn = std::move (turn);
                run->over = true;
            };
            if (run->stopper.stopped() || ! turn.trouble)
                return over();

            const auto kind = turn.trouble.kind;
            if (kind == Kind::signIn && plan && ! renewed)
            {
                renewed = renew = true; // 토큰이 막 끝났다: 새로 받아서 바로 다시
                continue;
            }
            // 잠깐 쉬면 될 것은 스스로 다시 묻는다
            static constexpr int busy[] = { 2, 6, 15 };
            auto seconds = -1;
            if (kind == Kind::busy && tries < 3)
                seconds = busy[tries];
            else if (kind == Kind::offline && tries < 1)
                seconds = 2;
            else if (kind == Kind::limit && turn.trouble.waitSeconds > 0 && turn.trouble.waitSeconds <= 75 && tries < 5)
                seconds = turn.trouble.waitSeconds + 1;
            if (seconds < 0)
                return over();
            ++tries;
            if (! run->rest (seconds))
                return over();
        }
    }
};

//==============================================================================
Chat::Chat (Link& l, Accounts& a) : link_ (l), accounts_ (a) { talk_ = "pulse-" + net::randomSecret().substring (0, 24); }

Chat::~Chat()
{
    *alive_ = false;
    stopTimer();
    if (run_ != nullptr)
        run_->stopper.stop();
    service::enough (service::Why::talk);
}

void Chat::changed()
{
    if (onChange)
        onChange();
}

Chat::Line& Chat::add (Line::Kind kind, const juce::String& text)
{
    lines_.push_back ({ kind, text, ++lastId_ });
    while (lines_.size() > 400)
        lines_.pop_front();
    return lines_.back();
}

juce::String Chat::doing() const
{
    switch (state_)
    {
        case State::idle: return {};
        case State::writing: return {}; // 글이 오는 것이 보인다
        case State::stopping: return u8 ("멈추는 중…");
        case State::working: return doing_ + u8 ("…");
        case State::waiting:
        {
            const std::scoped_lock sl (run_->lock);
            const auto left = (int) std::ceil ((double) (run_->waitUntil - juce::Time::currentTimeMillis()) / 1000.0);
            return left > 3 ? nameOf (mind_) + u8 (" 에 다시 물을 때까지 ") + juce::String (left) + u8 ("초…") : u8 ("다시 물어보는 중…");
        }
        case State::thinking: break;
    }
    return u8 ("생각하는 중…");
}

//==============================================================================
void Chat::say (const juce::String& words)
{
    const auto text = words.trim();
    if (text.isEmpty() || isBusy() || ! accounts_.of (accounts_.who()).connected)
        return;
    add (Line::Kind::person, text);
    matchMind();

    // 앱이 곁들이는 것: 지금의 곡과 고른 것. 대화의 첫 말에는 곡 전체를 (한 번 덜 물어봐도 되게)
    Step s;
    s.kind = Step::Kind::person;
    s.text = "<pulse>\n" + link_.tools().here (past_.empty()).trim() + "\n" + std::exchange (aside_, {}) + "</pulse>\n\n" + text;
    past_.push_back (std::move (s));
    rounds_ = turnChanges_ = 0;
    shortened_ = false;
    service::want (service::Why::talk, [this] { stop(); });
    next();
}

/** 상대나 모델이 바뀌었으면, 지나온 말에서 앞의 것만 아는 모양(부름 · 생각의 표시)을 빼고 글만 남긴다 */
void Chat::matchMind()
{
    const auto who = accounts_.who();
    const auto model = accounts_.model (who).id + (accounts_.of (who).plan ? "+" : "");
    if (who == mind_ && model == mindModel_)
        return;
    mind_ = who;
    mindModel_ = model;
    std::vector<Step> kept;
    for (auto& s : past_)
    {
        s.kept = juce::var();
        if (s.kind == Step::Kind::results || (s.kind == Step::Kind::mind && s.text.trim().isEmpty()))
            continue;
        kept.push_back (std::move (s));
    }
    past_ = std::move (kept);
}

/** 오래된 도구의 답을 줄인다 (그림은 빼고, 긴 글은 앞부분만). 마지막 keepTalks 번의 부탁은 그대로 둔다 */
void Chat::shorten (int keepTalks)
{
    size_t from = 0;
    for (size_t i = past_.size(); i-- > 0 && keepTalks > 0;)
        if (past_[i].kind == Step::Kind::person)
        {
            from = i;
            --keepTalks;
        }
    for (size_t i = 0; i < from; ++i)
        for (auto& r : past_[i].results)
        {
            juce::Array<juce::var> fresh;
            if (const auto* parts = r.content.getArray())
                for (const auto& p : *parts)
                    if (const auto text = p["text"].toString(); p["type"].toString() == "text")
                        fresh.add (object ({ { "type", "text" }, { "text", text.length() > 400 ? text.substring (0, 300) + " ... (shortened; call the tool again if you need it)" : text } }));
            r.content = fresh;
        }
}

/** 지금까지의 말을 보내고 답을 기다린다 */
void Chat::next()
{
    if (lastIn_ > 60000)
    {
        shorten (2);
        lastIn_ = 0;
    }
    Mind::Ask ask;
    ask.model = accounts_.model (mind_);
    ask.instructions = instructions();
    ask.talk = talk_;
    for (const auto& t : Tools::list())
        ask.tools.push_back ({ t.name, t.description, t.schema });

    run_ = std::make_shared<Run>();
    writing_ = 0;
    state_ = State::thinking;
    juce::Thread::launch ([run = run_, locker = accounts_.locker(), who = mind_, plan = accounts_.of (mind_).plan, ask, past = past_] { Run::think (run, locker, who, plan, ask, past); });
    startTimer (40);
    changed();
}

void Chat::timerCallback()
{
    if (run_ == nullptr)
        return stopTimer();
    if (run_->over)
    {
        stopTimer();
        return finished();
    }
    if (state_ == State::stopping)
        return;

    juce::String text, preparing;
    auto waiting = false;
    {
        const std::scoped_lock sl (run_->lock);
        waiting = run_->waitUntil > 0;
        if (! std::exchange (run_->fresh, false) && ! waiting)
            return;
        text = run_->text;
        preparing = run_->preparing;
    }
    if (text.isEmpty() && writing_ != 0) // 다시 묻는다: 하다 만 글은 지운다
    {
        lines_.erase (std::remove_if (lines_.begin(), lines_.end(), [this] (auto& l) { return l.id == writing_; }), lines_.end());
        writing_ = 0;
    }
    if (text.isNotEmpty())
    {
        if (writing_ == 0)
            writing_ = add (Line::Kind::mind, {}).id;
        for (auto& l : lines_)
            if (l.id == writing_)
                l.text = text;
    }
    const auto* tool = preparing.isNotEmpty() ? Tools::find (preparing) : nullptr;
    if (tool != nullptr)
        doing_ = tool->title;
    state_ = waiting ? State::waiting : tool != nullptr ? State::working : text.isNotEmpty() ? State::writing : State::thinking;
    changed();
}

/** 답이 다 왔다 (또는 못 받았다) */
void Chat::finished()
{
    auto turn = std::move (run_->turn);
    const auto stopped = run_->stopper.stopped();
    run_ = nullptr;
    used_.in += turn.in;
    used_.out += turn.out;
    lastIn_ = turn.in;

    const auto text = turn.text.trim();
    for (auto i = lines_.begin(); i != lines_.end(); ++i)
        if (i->id == writing_)
        {
            // 끊긴 답은 지운다: 다시 물으면 처음부터 새로 온다
            if (text.isEmpty() || (turn.trouble && ! stopped))
                lines_.erase (i);
            else
                i->text = text;
            break;
        }
    if (writing_ == 0 && text.isNotEmpty() && ! turn.trouble)
        add (Line::Kind::mind, text);
    writing_ = 0;

    if (! stopped && turn.trouble)
        return failed (turn.trouble);

    const auto broken = stopped || turn.cut; // 부름이 온전하지 않을 수 있다: 글만 남긴다
    if (! broken || text.isNotEmpty())
    {
        Step s;
        s.kind = Step::Kind::mind;
        s.text = text;
        if (! broken)
            s.kept = turn.kept;
        past_.push_back (std::move (s));
    }
    if (broken)
    {
        if (! stopped)
            add (Line::Kind::note, u8 ("답이 길어서 중간에 끊겼어요. 이어서 하려면 '계속해 줘' 라고 적어 주세요."));
        return rest();
    }
    calls_ = std::move (turn.calls);
    results_.clear();
    if (calls_.empty())
        return rest();
    work();
}

/** 부른 도구를 차례대로 하나씩. 다 했으면 결과를 보내고 다음 답을 기다린다 */
void Chat::work()
{
    if (results_.size() == calls_.size())
    {
        Step s;
        s.kind = Step::Kind::results;
        s.results = std::move (results_);
        past_.push_back (std::move (s));
        calls_.clear();
        results_.clear();
        if (state_ == State::stopping)
            return rest();
        if (++rounds_ >= 40)
        {
            add (Line::Kind::note, u8 ("한 번에 할 수 있는 만큼 했어요. 이어서 하려면 '계속해 줘' 라고 적어 주세요."));
            return rest();
        }
        return next();
    }

    const auto call = calls_[results_.size()];
    const auto answered = [this, call] (const juce::String& text, bool failed, const juce::MemoryBlock& picture = {}, const juce::String& type = {})
    {
        juce::Array<juce::var> content { object ({ { "type", "text" }, { "text", text } }) };
        if (picture.getSize() > 0)
            content.add (object ({ { "type", "image" }, { "mimeType", type }, { "data", juce::Base64::toBase64 (picture.getData(), picture.getSize()) } }));
        results_.push_back ({ call, content, failed });
    };
    if (state_ == State::stopping)
    {
        answered ("The person stopped you before this ran.", true);
        return work();
    }
    juce::var arguments;
    if (call.arguments.trim().isNotEmpty() && (juce::JSON::parse (call.arguments, arguments).failed() || ! arguments.isObject()))
    {
        answered ("The arguments were not a JSON object. Nothing was done.", true);
        return work();
    }
    if (! arguments.isObject())
        arguments = object ({});

    const auto* tool = Tools::find (call.name);
    doing_ = tool != nullptr ? tool->title : call.name;
    state_ = State::working;
    changed();
    link_.call (call.name, arguments, nameOf (mind_), [this, answered, alive = alive_, ticket = ticket_] (const Answer& a, const Link::Did& d)
    {
        if (! *alive || ticket != ticket_)
            return;
        answered (a.text, a.failed, a.picture, a.pictureType);
        if (! a.failed && a.said.isNotEmpty())
            add (Line::Kind::did, d.what);
        turnChanges_ += d.changed ? 1 : 0;
        // 부른 자리에서 바로 다음 것을 부르지 않는다: 화면이 그 사이에 그려진다
        juce::MessageManager::callAsync ([this, alive, ticket] { if (*alive && ticket == ticket_) work(); });
        changed();
    });
}

void Chat::rest()
{
    state_ = State::idle;
    service::enough (service::Why::talk);
    changed();
}

void Chat::failed (const Trouble& t)
{
    if (t.kind == Trouble::Kind::tooLong && ! std::exchange (shortened_, true))
    {
        shorten (1);
        return next();
    }
    const auto plan = accounts_.of (mind_).plan;
    const auto text = tell (t, mind_, plan);
    add (Line::Kind::trouble, text).why = t.kind;
    if (t.kind == Trouble::Kind::signIn)
        accounts_.lost (mind_, text);
    rest();
}

//==============================================================================
void Chat::stop()
{
    if (! isBusy() || state_ == State::stopping)
        return;
    state_ = State::stopping; // 하던 도구는 끝까지 한다 (반쯤 고친 채로 두지 않는다)
    if (run_ != nullptr)
        run_->stopper.stop();
    changed();
}

bool Chat::canTryAgain() const
{
    return ! isBusy() && ! lines_.empty() && lines_.back().kind == Line::Kind::trouble && ! past_.empty() && past_.back().kind != Step::Kind::mind && accounts_.of (accounts_.who()).connected;
}

void Chat::tryAgain()
{
    if (! canTryAgain())
        return;
    lines_.pop_back();
    matchMind();
    if (past_.empty())
        return changed();
    rounds_ = 0;
    service::want (service::Why::talk, [this] { stop(); });
    next();
}

void Chat::startOver()
{
    ++ticket_; // 하던 도구가 끝나도 여기로 오지 않는다
    if (run_ != nullptr)
        run_->stopper.stop();
    run_ = nullptr;
    stopTimer();
    past_.clear();
    lines_.clear();
    calls_.clear();
    results_.clear();
    aside_ = {};
    used_ = {};
    lastIn_ = 0;
    turnChanges_ = writing_ = 0;
    talk_ = "pulse-" + net::randomSecret().substring (0, 24);
    rest();
}

int Chat::undoable() const { return isBusy() ? 0 : juce::jmin (turnChanges_, link_.tools().undoable()); }

void Chat::undoLast()
{
    const auto steps = undoable();
    if (steps == 0)
        return;
    turnChanges_ = 0;
    link_.call ("undo", object ({ { "steps", steps } }), u8 ("나"), [this, alive = alive_] (const Answer& a, const Link::Did& d)
    {
        if (! *alive)
            return;
        add (a.failed ? Line::Kind::note : Line::Kind::did, a.failed ? u8 ("되돌리지 못했어요") : d.what);
        if (! a.failed)
            aside_ = "The person took your last changes back with undo: " + a.text + "\n";
        changed();
    });
}

} // namespace pd::ai
