#pragma once

#include "Patch.h"

namespace pd::sounds
{

/** 소리 하나를 연주하는 판: 연주 엔진 셋 가운데 하나 + 이펙트. 오디오 스레드에서만 쓴다 (소리를 바꿀 때는 부르는 쪽이 잠근다). */
class Rack
{
public:
    static constexpr int maxArticulations = 16;
    static constexpr float headroom = 0.2f; // -14 dB

    void prepare (double rate, int maxBlock)
    {
        rate_ = rate > 0.0 ? rate : 48000.0;
        block_ = juce::jmax (64, maxBlock);
        sampler_.prepare (rate_);
        synth_.prepare (rate_);
        organ_.prepare (rate_);
        fx_.prepare (rate_);
        left_.assign ((size_t) block_, 0.0f);
        right_.assign ((size_t) block_, 0.0f);
        idle_ = 0;
        refresh();
    }

    /** 소리를 바꾼다. 울리던 것은 멈춘다. 옛 묶음은 돌려준다 (잠금을 푼 뒤에 지우게). */
    std::shared_ptr<SoundPack> load (const Patch* patch, std::shared_ptr<SoundPack> pack)
    {
        stop();
        patch_ = patch;
        std::swap (pack_, pack);
        sampler_.setPack (pack_.get());
        noiseGroup_ = downGroup_ = upGroup_ = -1;
        layers_.clear();
        if (patch_ != nullptr)
        {
            for (const auto& a : patch_->articulations)
            {
                auto layers = a.layers;
                for (size_t i = 0; i < layers.size(); ++i)
                    layers[i].group = pack_ != nullptr ? pack_->groupIndex (a.groups[i]) : -1;
                layers.erase (std::remove_if (layers.begin(), layers.end(), [] (const Layer& l) { return l.group < 0; }), layers.end());
                layers_.push_back (std::move (layers));
            }
            if (pack_ != nullptr)
            {
                noiseGroup_ = pack_->groupIndex (patch_->noiseGroup);
                downGroup_ = pack_->groupIndex (patch_->pedalDownGroup);
                upGroup_ = pack_->groupIndex (patch_->pedalUpGroup);
            }
            for (int i = 0; i < Patch::maxMacros; ++i)
                macros_[(size_t) i] = i < (int) patch_->macros.size() ? patch_->macros[(size_t) i].start : 0.0f;
        }
        noteArt_.fill (0);
        fx_.clear();
        idle_ = 0;
        refresh();
        return pack;
    }

    const Patch* patch() const { return patch_; }
    void setMacro (int i, float v)
    {
        if (juce::isPositiveAndBelow (i, Patch::maxMacros) && macros_[(size_t) i] != v)
        {
            macros_[(size_t) i] = v;
            dirty_ = true;
        }
    }
    void setGain (float g) { gain_ = g; }
    void setArticulation (int a) { articulation_ = a; }
    void setOffline (bool o) { sampler_.setOffline (o); }

    //==============================================================================
    /** art < 0 이면 지금 고른 주법으로 */
    void noteOn (int note, float velocity, int art = -1)
    {
        if (patch_ == nullptr)
            return;
        idle_ = 0;
        const auto engine = patch_->engine;
        if (dirty_)
            refresh();
        if (engine == Patch::Engine::synth)
            synth_.noteOn (note, velocity, values_.synth);
        else if (engine == Patch::Engine::organ)
            organ_.noteOn (note, values_.organ);
        else if (! layers_.empty())
        {
            const auto a = juce::jlimit (0, (int) layers_.size() - 1, art >= 0 ? art : articulation_);
            const auto& play = plays_[(size_t) a];
            if (play.mono)
            {
                held_.erase (std::remove (held_.begin(), held_.end(), note), held_.end());
                held_.push_back (note);
                lastVelocity_ = velocity;
            }
            sampler_.noteOn (note, velocity, layers_[(size_t) a], a, play);
        }
    }
    void noteOff (int note)
    {
        if (patch_ == nullptr)
            return;
        if (patch_->engine == Patch::Engine::synth)
            synth_.noteOff (note, values_.synth);
        else if (patch_->engine == Patch::Engine::organ)
            organ_.noteOff (note);
        else if (! layers_.empty())
        {
            if (const auto a = juce::jlimit (0, (int) layers_.size() - 1, articulation_); plays_[(size_t) a].mono)
            {
                const auto current = ! held_.empty() && held_.back() == note;
                held_.erase (std::remove (held_.begin(), held_.end(), note), held_.end());
                if (! current)
                    return;
                if (! held_.empty() && ! sampler_.sustained())
                {
                    sampler_.noteOn (held_.back(), lastVelocity_, layers_[(size_t) a], a, plays_[(size_t) a]); // 아직 누르고 있는 앞 음으로
                    return;
                }
            }
            sampler_.noteOff (note, plays_.data(), noiseGroup_);
        }
    }
    void sustain (bool down)
    {
        sampler_.setSustain (down, plays_.data(), patch_ != nullptr && patch_->engine == Patch::Engine::sampler ? downGroup_ : -1, upGroup_);
        synth_.setSustain (down);
        organ_.setSustain (down);
    }
    void bend (float b) // -1 … 1
    {
        sampler_.setBend (b);
        synth_.setBend (b);
    }
    void mod (float m)
    {
        sampler_.setMod (m);
        synth_.setMod (m);
        // 오르간은 모드 휠로 스피커 빠르기를 바꾼다
        const auto fast = m > 0.5f;
        if (patch_ != nullptr && patch_->engine == Patch::Engine::organ && fast != wheelFast_)
        {
            wheelFast_ = fast;
            dirty_ = true;
        }
    }
    void expression (float e) { expression_ = e; }
    void releaseAll()
    {
        held_.clear();
        sampler_.releaseAll (plays_.data());
        synth_.releaseAll();
        organ_.releaseAll();
    }
    void stop()
    {
        held_.clear();
        sampler_.allOff();
        synth_.allOff();
        organ_.allOff();
        expression_ = 1.0f;
    }
    /** 처음부터 다시: 울림의 꼬리와 물결까지. 같은 곡은 언제 뽑아도 같은 소리가 나게 */
    void restart()
    {
        stop();
        fx_.clear();
        idle_ = 0;
        first_ = true;
        dirty_ = dirty_ || wheelFast_;
        wheelFast_ = false;
    }
    int sounding() const { return sampler_.sounding() + synth_.sounding() + (organ_.silent() ? 0 : 1); }
    int dropouts() const { return sampler_.dropouts(); }

    /** left · right 에 더한다 (n 은 prepare 의 maxBlock 이하) */
    void render (float* left, float* right, int n, float bpm)
    {
        if (patch_ == nullptr || n <= 0)
            return;
        // 다 사그라들고 울림까지 끝났으면 쉰다 (트랙이 많을 때 배터리와 CPU 를 아낀다)
        const auto busy = sounding() > 0;
        idle_ = busy ? 0 : idle_ + n;
        if (! busy && idle_ > (int) (rate_ * (0.3 + (values_.fx.reverb > 0.001f ? values_.fx.reverbTime * 1.4 : 0.0) + (values_.fx.echo > 0.001f ? 5.0 : 0.0) + (values_.fx.strings > 0.001f ? 3.0 : 0.0))))
            return;
        if (dirty_)
            refresh();
        std::fill (left_.begin(), left_.begin() + n, 0.0f);
        std::fill (right_.begin(), right_.begin() + n, 0.0f);
        auto* l = left_.data();
        auto* r = right_.data();
        switch (patch_->engine)
        {
            case Patch::Engine::synth:   synth_.render (l, r, n, values_.synth, bpm); break;
            case Patch::Engine::organ:   organ_.render (l, r, n, values_.organ, 1.0f); break;
            case Patch::Engine::sampler:
                sampler_.render (l, r, n, plays_.data());
                // 녹음은 가장 센 한 음이 0 dB 로 들리게 맞춰 있다: 화음을 칠 자리를 비워 두고 이펙트로 보낸다
                for (int i = 0; i < n; ++i)
                {
                    l[i] *= headroom;
                    r[i] *= headroom;
                }
                break;
        }
        fx_.process (l, r, n, values_.fx, bpm, sampler_.sustained());
        const auto goal = gain_ * expression_;
        if (std::exchange (first_, false))
            level_ = goal;
        const auto step = (goal - level_) / (float) n;
        for (int i = 0; i < n; ++i)
        {
            level_ += step;
            left[i] += l[i] * level_;
            right[i] += r[i] * level_;
        }
    }

    const Values& values() const { return values_; }

private:
    void refresh()
    {
        dirty_ = false;
        if (patch_ == nullptr)
            return;
        values_ = patch_->values;
        const auto turn = [this] (Values& v)
        {
            for (size_t i = 0; i < patch_->macros.size(); ++i)
                for (const auto& t : patch_->macros[i].targets)
                    t.knob->set (v, t.from + (t.to - t.from) * std::pow (macros_[i], t.curve));
        };
        turn (values_);
        if (wheelFast_)
            values_.fx.fast = ! values_.fx.fast;
        // 주법마다 다른 값: 패치와 손잡이의 값 위에 그 주법의 값
        for (size_t a = 0; a < juce::jmin (patch_->articulations.size(), plays_.size()); ++a)
        {
            if (patch_->articulations[a].values.empty())
            {
                plays_[a] = values_.play;
                continue;
            }
            auto v = values_;
            for (const auto& [k, x] : patch_->articulations[a].values)
                k->set (v, x);
            plays_[a] = v.play;
        }
        if (patch_->articulations.empty())
            plays_[0] = values_.play;
    }

    double rate_ = 48000.0;
    int block_ = 512, idle_ = 0, articulation_ = 0;
    const Patch* patch_ = nullptr;
    std::shared_ptr<SoundPack> pack_;
    Values values_;
    std::array<Play, maxArticulations> plays_ {};
    std::vector<std::vector<Layer>> layers_;
    std::array<float, Patch::maxMacros> macros_ {};
    std::array<int8_t, 128> noteArt_ {};
    std::vector<int> held_ = [] { std::vector<int> v; v.reserve (128); return v; }();
    float lastVelocity_ = 0.8f, gain_ = 1.0f, level_ = 1.0f, expression_ = 1.0f;
    int noiseGroup_ = -1, downGroup_ = -1, upGroup_ = -1;
    bool dirty_ = true, wheelFast_ = false, first_ = true; // first_: 처음부터 다시 시작한 다음의 첫 블록
    Sampler sampler_;
    Synth synth_;
    Organ organ_;
    FxChain fx_;
    std::vector<float> left_, right_;
};

} // namespace pd::sounds
