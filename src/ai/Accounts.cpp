#include "Accounts.h"
#include "Json.h"
#include "../Edition.h"
#include "../net/Vault.h"

namespace pd::ai
{

static juce::String u8 (const char* t) { return juce::String::fromUTF8 (t); }

bool Accounts::planAllowed() { return edition::chatGptPlan; }
bool Accounts::canReach() { return net::Wire::canBeSecure(); }

//==============================================================================
void Accounts::Locker::load()
{
    const juce::ScopedLock sl (lock);
    if (std::exchange (loaded, true))
        return;
    const auto v = juce::JSON::parse (net::vault::read (file));
    for (const auto w : everyone)
        if (const auto k = v["keys"][idOf (w).toRawUTF8()].toString(); k.isNotEmpty())
            keys[w] = k;
    saved = plan::Saved::from (v["plan"]);
}

bool Accounts::Locker::save() const
{
    const juce::ScopedLock sl (lock);
    const auto all = object ({});
    for (const auto& [w, k] : keys)
        put (all, idOf (w).toRawUTF8(), k);
    return net::vault::write (file, juce::JSON::toString (object ({ { "keys", all }, { "plan", saved.json() } }), true));
}

plan::Places Accounts::Locker::places() const { return base.isEmpty() ? plan::Places() : plan::Places::under (base + "/auth"); }

std::shared_ptr<const Mind> Accounts::Locker::mind (Who w) const
{
    std::shared_ptr<Mind> m = Mind::of (w);
    if (base.isNotEmpty())
        m->base = base + "/" + idOf (w);
    return m;
}

juce::String Accounts::Locker::secret (Who w, bool renew, Trouble& trouble, net::Stopper& stopper)
{
    // 쥐고 있는 동안 토큰을 새로 받는다: 한 번 쓴 갱신 토큰은 다시 못 쓰므로 둘이 함께 하면 안 된다
    const juce::ScopedLock sl (lock);
    load();
    if (const auto k = keys.find (w); k != keys.end())
        return k->second;
    if (w == Who::chatgpt && saved.mayAsk())
    {
        auto changed = false;
        const auto t = plan::token (saved, places(), renew, changed, trouble, stopper);
        if (changed)
            save();
        return t;
    }
    trouble = { Trouble::Kind::signIn };
    return {};
}

//==============================================================================
Accounts::Accounts (const juce::File& folder) : file_ (folder.getChildFile ("ai-chat.json"))
{
    net::Wire::prepare();
    net::vault::prepare();
    locker_->file = folder.getChildFile ("ai.accounts");
    locker_->base = juce::SystemStats::getEnvironmentVariable ("PD_AI_BASE", {}); // 흉내 서버 (데스크톱에서 만들 때)

    const auto v = juce::JSON::parse (file_);
    for (const auto w : everyone)
    {
        auto& s = states_[w];
        const auto a = v["accounts"][idOf (w).toRawUTF8()];
        s.connected = a.isObject() && (! (bool) a["plan"] || planAllowed());
        if (! s.connected)
            continue;
        s.plan = a["plan"];
        s.label = a["label"].toString();
        s.model = a["model"].toString();
        s.asked = (juce::int64) a["asked"];
        if (const auto* list = a["models"].getArray())
            for (const auto& m : *list)
                s.models.push_back ({ m["id"].toString(), m["name"].toString(), (int) m["most"] });
    }
    who_ = whoIs (v["who"].toString()).value_or (Who::chatgpt);
    if (! states_[who_].connected)
        for (const auto w : everyone)
            if (states_[w].connected)
                who_ = w;
}

Accounts::~Accounts()
{
    *alive_ = false;
    for (auto& [w, job] : jobs_)
    {
        juce::ignoreUnused (w);
        job->stopper.stop();
    }
}

void Accounts::useServersForTest (const juce::String& base) { locker_->base = base; }

void Accounts::save() const
{
    const auto all = object ({});
    for (const auto& [w, s] : states_)
    {
        if (! s.connected)
            continue;
        juce::Array<juce::var> models;
        for (const auto& m : s.models)
            models.add (object ({ { "id", m.id }, { "name", m.name }, { "most", m.most } }));
        put (all, idOf (w).toRawUTF8(), object ({ { "plan", s.plan }, { "label", s.label }, { "model", s.model }, { "models", models }, { "asked", s.asked } }));
    }
    file_.getParentDirectory().createDirectory();
    file_.replaceWithText (juce::JSON::toString (object ({ { "who", idOf (who_) }, { "accounts", all } }), true));
}

void Accounts::changed()
{
    if (onChange)
        onChange();
}

bool Accounts::any() const
{
    return std::any_of (states_.begin(), states_.end(), [] (auto& s) { return s.second.connected; });
}

void Accounts::choose (Who w)
{
    who_ = w;
    save();
    changed();
}

Model Accounts::model (Who w) const
{
    const auto& s = states_.at (w);
    for (const auto& m : s.models)
        if (m.id == s.model)
            return m;
    return s.models.empty() ? Model { s.model, s.model } : s.models.front();
}

void Accounts::chooseModel (Who w, const juce::String& id)
{
    states_[w].model = id;
    save();
    changed();
}

//==============================================================================
void Accounts::start (Who w, Busy busy, std::function<void (Job&)> work)
{
    if (const auto before = jobs_.find (w); before != jobs_.end())
        before->second->stopper.stop();
    const auto job = std::make_shared<Job>();
    jobs_[w] = job;
    states_[w].busy = busy;
    states_[w].problem = {};
    juce::Thread::launch ([this, w, job, work = std::move (work), alive = alive_]
    {
        work (*job);
        juce::MessageManager::callAsync ([this, w, job, alive] { if (*alive) done (w, job); });
    });
    changed();
}

void Accounts::done (Who w, const std::shared_ptr<Job>& job)
{
    const auto mine = jobs_.find (w);
    if (mine == jobs_.end() || mine->second != job)
        return; // 그만두었거나 새로 시작했다
    jobs_.erase (mine);
    auto& s = states_[w];
    if (job->notOurs) // 남의 주소가 돌아왔다: 우리 것을 마저 기다린다
    {
        s.busy = Busy::browser;
        return;
    }
    s.busy = Busy::no;
    s.problem = job->problem;
    listener_ = nullptr;
    if (job->connected)
    {
        s.connected = true;
        s.plan = job->plan;
        s.label = job->label;
        s.models = job->models;
        s.model = {};
        s.asked = juce::Time::currentTimeMillis();
        who_ = w;
        save();
    }
    changed();
    if (job->connected && onReady)
        onReady (w);
}

void Accounts::cancel (Who w)
{
    if (const auto job = jobs_.find (w); job != jobs_.end())
    {
        job->second->stopper.stop();
        jobs_.erase (job);
    }
    if (w == Who::chatgpt)
    {
        listener_ = nullptr;
        attempt_ = {};
    }
    states_[w].busy = Busy::no;
    states_[w].problem = {};
    changed();
}

void Accounts::lost (Who w, const juce::String& problem)
{
    states_[w].connected = false;
    states_[w].problem = problem;
    save();
    changed();
}

void Accounts::dismissProblem (Who w)
{
    if (states_[w].problem.isEmpty())
        return;
    states_[w].problem = {};
    changed();
}

/** 이 비밀로 고를 수 있는 모델들. 안 되면 까닭 */
static std::vector<Model> modelsOf (const Mind& mind, const juce::String& secret, net::Stopper& stopper, Trouble& trouble)
{
    const auto r = net::exchange (mind.askModels (secret), stopper);
    if (! r.ok())
    {
        trouble = mind.trouble (r);
        return {};
    }
    auto models = mind.readModels (r.json());
    if (models.empty())
        trouble = { Trouble::Kind::plan };
    return models;
}

/** 붙여 넣은 것이 누구의 키로 보이는지 */
static std::optional<Who> guess (const juce::String& key)
{
    if (key.startsWith ("sk-ant-"))
        return Who::claude;
    if (key.startsWith ("sk-"))
        return Who::chatgpt;
    if (key.startsWith ("AIza") || key.startsWith ("AQ."))
        return Who::gemini;
    return {};
}

void Accounts::useKey (Who w, const juce::String& text)
{
    const auto key = text.trim().unquoted();
    const auto say = [this, w] (const juce::String& problem)
    {
        states_[w].problem = problem;
        changed();
    };
    if (key.length() < 20 || key.containsAnyOf (" \t\r\n") || key.startsWith ("http"))
        return say (u8 ("키가 아닌 것 같아요. 만든 키를 통째로 복사해서 붙여 넣어 주세요."));
    if (const auto other = guess (key); other.has_value() && *other != w)
        return say (u8 ("이건 ") + nameOf (*other) + u8 (" 의 키예요."));

    start (w, Busy::checking, [w, key, locker = locker_] (Job& job)
    {
        Trouble trouble;
        job.models = modelsOf (*locker->mind (w), key, job.stopper, trouble);
        job.problem = tell (trouble, w, false);
        if (trouble || job.stopper.stopped())
            return;
        job.connected = true;
        job.label = u8 ("…") + key.getLastCharacters (4);
        const juce::ScopedLock sl (locker->lock);
        locker->load();
        if (w == Who::chatgpt)
            plan::signOut (locker->saved, locker->places(), job.stopper); // 둘 중 하나만
        locker->keys[w] = key;
        if (! locker->save())
            job.problem = u8 ("이 기기에 키를 잠가 두지 못했어요. 앱을 끄면 다시 넣어야 해요.");
    });
}

void Accounts::signIn (bool another)
{
    if (! planAllowed())
        return;
    cancel (Who::chatgpt);
   #if JUCE_ANDROID
    listener_ = std::make_unique<net::LoopbackListener> (juce::String (PULSE_APP_ID) + ":/ai");
   #else
    listener_ = std::make_unique<net::LoopbackListener>();
   #endif
    auto& s = states_[Who::chatgpt];
    const auto redirect = listener_->address();
    if (redirect.isEmpty())
    {
        listener_ = nullptr;
        s.problem = u8 ("로그인을 기다릴 자리를 열지 못했어요. 앱을 다시 켜고 해 주세요.");
        return changed();
    }
    listener_->onRedirect = [this, alive = alive_] (const juce::String& address) { juce::MessageManager::callAsync ([this, address, alive] { if (*alive) returned (address); }); };
    s.busy = Busy::browser;
    s.problem = {};
    changed();

    // 앞에 쓰던 계정을 알려면 잠가 둔 것을 열어 봐야 한다
    juce::Thread::launch ([this, another, redirect, locker = locker_, alive = alive_]
    {
        plan::Attempt attempt;
        {
            const juce::ScopedLock sl (locker->lock);
            locker->load();
            net::Stopper stopper;
            if (another && locker->saved.refresh.isNotEmpty())
                plan::signOut (locker->saved, locker->places(), stopper); // 앞 계정의 토큰을 남겨 두지 않는다
            attempt = plan::begin (locker->saved, locker->places(), redirect, another);
            locker->save();
        }
        juce::MessageManager::callAsync ([this, attempt, alive]
        {
            if (! *alive || listener_ == nullptr || listener_->address() != attempt.redirect)
                return;
            attempt_ = attempt;
            if (onBrowser)
                onBrowser (attempt.address);
            juce::Timer::callAfterDelay (10 * 60 * 1000, [this, state = attempt.state, alive]
            {
                if (*alive && attempt_.state == state && isWaitingForBrowser())
                    cancel (Who::chatgpt);
            });
        });
    });
}

void Accounts::returned (const juce::String& address)
{
    if (! isWaitingForBrowser() || attempt_.state.isEmpty())
        return;
    start (Who::chatgpt, Busy::checking, [address, attempt = attempt_, locker = locker_] (Job& job)
    {
        const juce::ScopedLock sl (locker->lock);
        const auto problem = plan::finish (locker->saved, locker->places(), attempt, address, job.stopper);
        job.notOurs = problem == "?";
        if (job.notOurs)
            return;
        job.problem = problem;
        if (problem.isEmpty() && ! locker->saved.mayAsk())
            job.problem = u8 ("ChatGPT 요금제를 쓰는 것이 허락되지 않았어요. 다시 누르고 요금제 사용을 허락해 주세요.");
        if (job.problem.isEmpty())
        {
            Trouble trouble;
            job.models = modelsOf (*locker->mind (Who::chatgpt), locker->saved.access, job.stopper, trouble);
            job.problem = tell (trouble, Who::chatgpt, true);
            job.connected = ! trouble;
            job.plan = true;
            job.label = locker->saved.email;
            locker->keys.erase (Who::chatgpt); // 둘 중 하나만
        }
        if (! locker->save() && job.connected)
            job.problem = u8 ("이 기기에 로그인을 잠가 두지 못했어요. 앱을 끄면 다시 로그인해야 해요.");
    });
}

void Accounts::forget (Who w)
{
    cancel (w);
    const auto wasPlan = states_[w].plan;
    states_[w] = {};
    for (const auto other : everyone)
        if (! states_[who_].connected && states_[other].connected)
            who_ = other;
    save();
    juce::Thread::launch ([w, wasPlan, locker = locker_]
    {
        const juce::ScopedLock sl (locker->lock);
        locker->load();
        net::Stopper stopper;
        if (wasPlan)
            plan::signOut (locker->saved, locker->places(), stopper);
        locker->keys.erase (w);
        locker->save();
    });
    changed();
}

void Accounts::refresh (Who w)
{
    auto& s = states_[w];
    if (! s.connected || s.busy != Busy::no || juce::Time::currentTimeMillis() - s.asked < 24 * 60 * 60 * 1000)
        return;
    s.asked = juce::Time::currentTimeMillis();
    juce::Thread::launch ([this, w, locker = locker_, alive = alive_]
    {
        net::Stopper stopper;
        Trouble trouble;
        const auto secret = locker->secret (w, false, trouble, stopper);
        const auto models = trouble ? std::vector<Model>() : modelsOf (*locker->mind (w), secret, stopper, trouble);
        juce::MessageManager::callAsync ([this, w, models, alive]
        {
            if (! *alive || models.empty() || ! states_[w].connected)
                return; // 다음에 다시. 정말 못 쓰게 되었으면 말을 걸 때 안다
            states_[w].models = models;
            save();
            changed();
        });
    });
}

} // namespace pd::ai
