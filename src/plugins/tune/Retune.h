#pragma once

#include "../sounds/Dsp.h"
#include <atomic>

/** 노래의 음높이 고치기. JUCE 도 남의 코드도 쓰지 않는다. 교과서에 있는 방법이다:
    - 음높이: 두 배로 겹쳐 놓은 자기 상관(정규화)에서 첫 큰 봉우리 (P. McLeod · G. Wyvill 2005)
    - 자연스럽게: 한 주기씩 잘라 창을 씌워 새 간격으로 다시 놓는다 (주기에 맞춘 겹쳐 더하기, E. Moulines · F. Charpentier 1990).
      목소리의 울림(포먼트)은 조각 안에 그대로 들어 있어서 음을 옮겨도 목소리가 얇아지거나 굵어지지 않는다.
    - 연주용: 읽는 자리의 빠르기를 바꾸고, 멀어지면 한 주기를 건너뛰며 이어 붙인다. 거의 늦지 않는다. */
namespace pd::tune
{
namespace dsp = pd::sounds::dsp;

struct Settings
{
    int notes = 0xfff;       // 비트 i = 음 i (C = 0) 를 쓴다
    float amount = 1.0f;     // 얼마나 고칠지
    float speed = 0.08f;     // 따라가는 시간 (초). 0 = 바로 (기계 같은 소리)
    float hold = 0.5f;       // 지금 음을 붙들고 있는 정도 (옆 음으로 쉽게 넘어가지 않게)
    float vibrato = 0.0f;    // 빠른 흔들림을 얼마나 그대로 둘지
    float offset = 0.0f;     // 반음
    float shift = 0.0f;      // 음 옮기기 (반음)
    float formant = 0.0f;    // 목소리 굵기 (반음, + = 얇게)
    float reference = 440.0f;
    float mix = 1.0f;
    bool live = false;       // 연주용 (거의 늦지 않게)
};

//==============================================================================
/** 음높이 찾기. 1/4 로 줄인 소리에서 자기 상관을 재고, 봉우리의 자리를 소수까지 읽는다 */
class Finder
{
public:
    void prepare (double rate)
    {
        step_ = std::max (1, (int) std::lround (rate / 12000.0));
        rate_ = (float) (rate / step_);
        low_[0].set (dsp::Biquad::Kind::lowpass, 2200.0f, 0.54f, 0.0f, (float) rate);
        low_[1].set (dsp::Biquad::Kind::lowpass, 2200.0f, 1.31f, 0.0f, (float) rate);
        maxLag_ = std::min (size / 2 - 2, (int) (rate_ / 70.0f));
        minLag_ = std::max (3, (int) (rate_ / 1100.0f));
        window_ = std::min (size - maxLag_ - 2, (int) (rate_ * 0.026f));
        reset();
    }
    void reset() noexcept
    {
        std::fill (std::begin (ring_), std::end (ring_), 0.0f);
        for (auto& f : low_) f.clear();
        count_ = at_ = 0;
        period = 0.0f;
        clarity = 0.0f;
    }
    void push (float x) noexcept
    {
        x = low_[1].tick (0, low_[0].tick (0, x));
        if (++count_ < step_)
            return;
        count_ = 0;
        ring_[at_ & (size - 1)] = x;
        ++at_;
    }
    /** 재는 곳의 가운데가 지금보다 얼마나 앞인지 (표본) */
    float behind() const noexcept { return 0.5f * ((float) (used_ * step_) + period); }
    /** 지금까지 들은 소리의 한 주기 (원래 빠르기의 표본 수). 음이 아니면 0 */
    void find() noexcept
    {
        // 앞에서 찾은 음이 있으면 그 주기에 맞춘 짧은 창으로 (덜 늦다), 잘 안 맞으면 긴 창으로 다시
        const auto last = period;
        if (last > 0.0f && look (std::clamp ((int) (2.6f * last / (float) step_), (int) (0.009f * rate_), window_)) && clarity > 0.86f && std::abs (period / last - 1.0f) < 0.15f)
            return;
        period = last;
        look (window_);
    }

    float period = 0.0f, clarity = 0.0f;

private:
    bool look (int window) noexcept
    {
        used_ = window;
        const auto length = window + maxLag_ + 2;
        float x[size + 16]; // 열여섯씩 견주느라 끝을 조금 넘겨 읽는다
        for (int i = 0; i < length; ++i)
            x[i] = ring_[(at_ - length + i) & (size - 1)];
        std::fill (x + length, x + length + 16, 0.0f);

        // 가장 새로운 창 [끝 - window, 끝) 과, 그보다 lag 만큼 앞의 창을 견준다. 앞 창의 에너지는 하나씩 더하고 빼며 잇는다
        const auto* now = x + length - window;
        float energy = 0.0f;
        for (int j = 0; j < window; ++j)
            energy += now[j] * now[j];
        if (energy < 2.0e-7f * (float) window)
        {
            period = clarity = 0.0f;
            return false;
        }
        float before = energy;
        constexpr int together = 16; // 열여섯 자리를 한꺼번에: 자리마다 더하는 차례는 하나씩 할 때와 같다
        float alike[size / 2 + together];
        for (int from = 0; from <= maxLag_ + 1; from += together)
        {
            dsp::F4 sum[together / 4] {};
            const auto top = std::min (from + together - 1, maxLag_ + 1); // 이 묶음에서 가장 먼 자리
            const auto* then = now - top;
            for (int j = 0; j < window; ++j)
                for (int v = 0; v < together / 4; ++v)
                    sum[v] += dsp::load (then + j + 4 * v) * now[j];
            float r[together];
            for (int v = 0; v < together / 4; ++v)
                dsp::store (r + 4 * v, sum[v]);
            for (int lag = from; lag <= top; ++lag)
                alike[lag] = r[top - lag];
        }
        for (int lag = 0; lag <= maxLag_ + 1; ++lag)
        {
            const auto* then = now - lag;
            n_[lag] = 2.0f * alike[lag] / (energy + before + 1.0e-12f);
            if (lag <= maxLag_)
                before += then[-1] * then[-1] - then[window - 1] * then[window - 1];
        }
        // 0 근처의 봉우리를 벗어난 뒤, 올라갔다 내려오는 덩어리마다 가장 높은 곳
        int lag = 1;
        while (lag < maxLag_ && n_[lag] > 0.0f)
            ++lag;
        float best = 0.0f;
        int peaks[24], found = 0;
        while (lag <= maxLag_ && found < 24)
        {
            while (lag <= maxLag_ && n_[lag] <= 0.0f)
                ++lag;
            int top = lag;
            while (lag <= maxLag_ && n_[lag] > 0.0f)
            {
                if (n_[lag] > n_[top])
                    top = lag;
                ++lag;
            }
            if (top <= maxLag_ && top >= minLag_ && n_[top] > 0.3f)
            {
                peaks[found++] = top;
                best = std::max (best, n_[top]);
            }
        }
        if (found == 0 || best < 0.6f)
        {
            period = 0.0f;
            clarity = best;
            return false;
        }
        // 첫 번째로 '거의 가장 높은' 봉우리 (두 주기 · 세 주기를 고르지 않게)
        int chosen = peaks[0];
        for (int i = 0; i < found; ++i)
            if (n_[peaks[i]] >= 0.9f * best)
            {
                chosen = peaks[i];
                break;
            }
        // 앞에서 찾은 주기와 가까운 봉우리가 거의 같이 높으면 그쪽 (한 옥타브씩 튀지 않게)
        if (period > 0.0f)
            for (int i = 0; i < found; ++i)
                if (n_[peaks[i]] >= 0.86f * best && std::abs ((float) (peaks[i] * step_) / period - 1.0f) < 0.12f)
                    chosen = peaks[i];
        const auto a = n_[chosen - 1], b = n_[chosen], c = n_[chosen + 1];
        const auto bend = a - 2.0f * b + c;
        const auto part = std::abs (bend) > 1.0e-9f ? dsp::clamp (0.5f * (a - c) / bend, -0.5f, 0.5f) : 0.0f;
        clarity = b;
        period = ((float) chosen + part) * (float) step_;
        return true;
    }

    static constexpr int size = 1024;
    float ring_[size] {}, n_[size] {};
    dsp::Biquad low_[2];
    int step_ = 4, count_ = 0, at_ = 0, maxLag_ = 170, minLag_ = 10, window_ = 312, used_ = 312;
    float rate_ = 12000.0f;
};

//==============================================================================
class Engine
{
public:
    static constexpr int chunk = 64;

    void prepare (double rate)
    {
        rate_ = (float) rate;
        longest_ = (int) std::ceil (rate / 72.0);
        const auto room = [] (int samples) { int n = 256; while (n < samples) n *= 2; return n; };
        in_.assign ((size_t) room (longest_ * 10 + 8 * chunk), 0.0f);
        out_.assign (in_.size(), 0.0f);
        mask_ = (int) in_.size() - 1;
        hop_ = std::max (chunk, (int) (rate * 0.005) / chunk * chunk);
        finder_.prepare (rate);
        reset();
    }
    void reset() noexcept
    {
        std::fill (in_.begin(), in_.end(), 0.0f);
        std::fill (out_.begin(), out_.end(), 0.0f);
        finder_.reset();
        now_ = 0;
        sinceFind_ = 0;
        voiced_ = false;
        period_ = 0.0f;
        correction_ = slow_ = waiting_ = 0.0f;
        note_ = -1;
        markCount_ = 0;
        head_ = 0.0;
        fade_ = 0.0f;
        first_ = true;
        ratio_ = 1.0f;
        pathCount_ = 0;
        shown.note.store (-1);
        shown.pitch.store (0.0f);
    }
    /** 소리가 늦어지는 표본 수 */
    int latency (bool live) const noexcept { return live ? (int) (0.003f * rate_) : (int) (2.6f * (float) longest_) + chunk; }

    /** 화면에 보일 것 */
    struct Shown
    {
        std::atomic<float> pitch { 0.0f }, target { 0.0f }, cents { 0.0f };
        std::atomic<int> note { -1 };
    } shown;

    /** 제자리에서: 모노 한 줄 */
    void process (float* x, int n, const Settings& s) noexcept
    {
        while (n > 0)
        {
            // 묶음의 끝이 chunk 의 배수에 오게 (블록 크기가 어떻든 같은 소리)
            const auto m = std::min (n, chunk - now_ % chunk);
            const auto live = s.live;
            if (live != wasLive_)
            {
                wasLive_ = live;
                markCount_ = 0;
                first_ = true;
                std::fill (out_.begin(), out_.end(), 0.0f);
            }
            for (int i = 0; i < m; ++i)
            {
                in_[(size_t) ((now_ + i) & mask_)] = x[i];
                finder_.push (x[i]);
            }
            const auto start = now_;
            now_ += m;
            sinceFind_ += m;
            if (now_ % chunk == 0 && sinceFind_ >= hop_)
            {
                listen (s, (float) sinceFind_ / rate_);
                sinceFind_ = 0;
                // 잰 소리가 난 때와 함께 적어 둔다: 늦게 내보내는 쪽은 그때의 값을 쓴다 (비브라토를 어긋나지 않게 따라간다)
                path_[pathCount_ & (maxPath - 1)] = { (double) now_ - (double) finder_.behind(), std::log2 (ratio_) };
                ++pathCount_;
            }
            if (live)
                splice (x, start, m, s);
            else
                overlap (x, start, m, s);
            x += m;
            n -= m;
            // 수가 끝없이 커지지 않게 (여섯 시간쯤마다)
            if (now_ > (1 << 30))
                rewind();
        }
    }

private:
    //==========================================================================
    /** 음을 듣고, 얼마나 옮길지 정한다 */
    void listen (const Settings& s, float seconds) noexcept
    {
        finder_.find();
        const auto heard = finder_.period > 0.0f && finder_.clarity > (voiced_ ? 0.72f : 0.82f);
        if (! heard)
        {
            // 짧게 끊기는 것(자음)은 앞의 음을 잠깐 기억한다
            silent_ += seconds;
            voiced_ = false;
            if (silent_ > 0.12f)
            {
                note_ = -1;
                correction_ *= std::exp (-seconds / 0.05f);
            }
            ratio_ = std::exp2 (s.shift / 12.0f);
            shown.note.store (-1, std::memory_order_relaxed);
            return;
        }
        const auto pitch = 69.0f + 12.0f * std::log2 (rate_ / finder_.period / s.reference);
        const auto fresh = note_ < 0 || silent_ > 0.12f;
        voiced_ = true;
        silent_ = 0.0f;
        period_ = finder_.period;

        // 갈 음: 가장 가까운 쓰는 음. 지금 음을 조금 더 붙든다
        const auto wanted = pitch + s.offset;
        int nearest = -1;
        float least = 1.0e9f;
        const auto mask = (s.notes & 0xfff) == 0 ? 0xfff : s.notes;
        for (int i = (int) std::floor (wanted) - 6; i <= (int) std::ceil (wanted) + 6; ++i)
        {
            if ((mask & (1 << (((i % 12) + 12) % 12))) == 0)
                continue;
            const auto far = std::abs ((float) i - wanted) - (i == note_ && ! fresh ? 0.45f * s.hold : 0.0f);
            if (far < least)
            {
                least = far;
                nearest = i;
            }
        }
        if (fresh)
            slow_ = wanted;
        // 새 음의 한가운데로 들어섰으면 바로 넘어가고, 두 음의 사이에서 흔들리는 것(큰 비브라토)은 한동안 머물러야 넘어간다
        auto changed = nearest != note_;
        if (changed && ! fresh)
        {
            waiting_ += seconds;
            if (std::abs ((float) nearest - wanted) > 0.32f && std::abs ((float) nearest - (float) note_) < 1.5f && waiting_ < 0.04f + 0.12f * s.hold)
            {
                nearest = note_;
                changed = false;
            }
        }
        if (nearest == note_ && std::abs ((float) note_ - wanted) < 0.5f)
            waiting_ = 0.0f;
        if (changed)
            waiting_ = 0.0f;
        note_ = nearest;

        // 빠른 흔들림(비브라토)은 남기고 느린 어긋남만 고칠 수도 있다
        slow_ += (wanted - slow_) * (1.0f - std::exp (-seconds / 0.11f));
        if (changed && ! fresh)
            slow_ = wanted;
        const auto measured = wanted + (slow_ - wanted) * dsp::clamp (s.vibrato, 0.0f, 1.0f);
        const auto away = (float) note_ - measured;
        if (s.speed < 0.004f)
            correction_ = away;
        else if (fresh)
            correction_ = away * std::min (1.0f, 0.02f / s.speed); // 새 음은 조금 미리 다가가서 시작한다
        else
            correction_ += (away - correction_) * (1.0f - std::exp (-seconds / s.speed));

        const auto moved = dsp::clamp (correction_, -12.0f, 12.0f) * dsp::clamp (s.amount, 0.0f, 1.0f);
        ratio_ = std::exp2 ((moved + s.shift) / 12.0f);
        shown.pitch.store (pitch, std::memory_order_relaxed);
        shown.target.store (pitch + moved, std::memory_order_relaxed);
        shown.cents.store ((wanted - (float) note_) * 100.0f, std::memory_order_relaxed);
        shown.note.store (note_, std::memory_order_relaxed);
    }

    //==========================================================================
    float read (double at) const noexcept
    {
        const auto i = (int) std::floor (at);
        const auto f = (float) (at - (double) i);
        const auto a = in_[(size_t) ((i - 1) & mask_)], b = in_[(size_t) (i & mask_)], c = in_[(size_t) ((i + 1) & mask_)], d = in_[(size_t) ((i + 2) & mask_)];
        const auto c1 = 0.5f * (c - a), c2 = a - 2.5f * b + 2.0f * c - 0.5f * d, c3 = 0.5f * (d - a) + 1.5f * (b - c);
        return ((c3 * f + c2) * f + c1) * f + b;
    }

    /** from 언저리의 모양이 far 만큼 떨어진 곳과 얼마나 닮았는지 (-1 … 1) */
    float likeness (int from, double far, int half, int stride) const noexcept
    {
        float ab = 0.0f, aa = 1.0e-9f, bb = 1.0e-9f;
        const auto whole = std::floor (far) == far;
        for (int j = -half; j <= half; j += stride)
        {
            const auto a = in_[(size_t) ((from + j) & mask_)];
            const auto b = whole ? in_[(size_t) ((from + j + (int) far) & mask_)] : read ((double) (from + j) + far);
            ab += a * b;
            aa += a * a;
            bb += b * b;
        }
        return ab / std::sqrt (aa * bb);
    }

    /** from 의 모양이 다시 나오는, period 와 가까운 거리 (소수 자리까지). period 가 음수면 앞쪽에서 찾는다 */
    double repeatAfter (double from, double period, float reachPart) const noexcept
    {
        const auto length = std::abs (period);
        const auto half = std::max (16, (int) (length * 0.5));
        const auto stride = std::max (1, half / 48);
        const auto reach = std::max (2, (int) (length * (double) reachPart));
        const auto base = (int) std::lround (from), centre = (int) std::lround (period);
        float best = -2.0f;
        int at = centre;
        for (int o = -reach; o <= reach; ++o)
        {
            // 재어 둔 주기에서 멀수록 조금 덜 믿는다
            const auto score = likeness (base, (double) (centre + o), half, stride) - 0.12f * (float) (o * o) / (float) (reach * reach);
            if (score > best)
            {
                best = score;
                at = centre + o;
            }
        }
        const auto a = likeness (base, (double) at - 0.5, half, stride), b = likeness (base, (double) at, half, stride), c = likeness (base, (double) at + 0.5, half, stride);
        const auto bend = a - 2.0f * b + c;
        return (double) at + (bend < -1.0e-9f ? (double) dsp::clamp (0.25f * (a - c) / bend, -0.75f, 0.75f) : 0.0);
    }

    /** 자연스럽게: 한 주기짜리 조각을 새 간격으로 */
    void overlap (float* x, int start, int m, const Settings& s) noexcept
    {
        const auto late = latency (false);
        if (first_)
        {
            first_ = false;
            markCount_ = 0;
            place_ = (double) (start - late);
            addMark (place_, 0.006f * rate_, false);
        }
        // 1) 들어온 소리에 주기마다 표시: 조각의 오른쪽 끝까지 들어온 곳까지만
        for (int guard = 0; guard < 64; ++guard)
        {
            const auto& last = marks_[(markCount_ - 1) & (maxMarks - 1)];
            const auto period = voiced_ ? std::min (period_, (float) longest_) : 0.006f * rate_;
            const auto next = last.at + (double) period;
            if (next + 0.66 * (double) period + 3.0 > (double) now_)
                break;
            if (! voiced_)
                addMark (next, period, false);
            else if (last.voiced)
                addMark (last.at + std::max (0.5 * (double) period, repeatAfter (last.at, (double) period, 0.14f)), period, true);
            else
            {
                // 목소리가 막 시작했다: 첫 주기에서 가장 큰 곳에 맞춘다 (조각의 가운데에 성대가 닫히는 때가 오게)
                auto top = next;
                float most = 0.0f;
                for (int o = (int) (-0.5f * period); o < (int) (0.5f * period); ++o)
                {
                    const auto v = std::abs (in_[(size_t) (((int) next + o) & mask_)]);
                    if (v > most) { most = v; top = std::floor (next) + o; }
                }
                addMark (std::max (last.at + 0.5 * (double) period, top), period, true);
            }
        }
        // 2) 나갈 자리에 조각 놓기
        const auto until = (double) (now_ - late) + (double) (longest_ + 2);
        const auto thin = std::exp2 (dsp::clamp (s.formant, -12.0f, 12.0f) / 12.0f);
        for (int guard = 0; guard < 256 && place_ < until; ++guard)
        {
            // 놓을 자리에서 가장 가까운 표시 (다음 표시가 있어야 조각의 오른쪽 길이를 안다)
            int pick = std::max (1, markCount_ - 2);
            for (int k = markCount_ - 2; k > std::max (1, markCount_ - maxMarks + 2); --k)
            {
                if (std::abs (marks_[k & (maxMarks - 1)].at - place_) <= std::abs (marks_[pick & (maxMarks - 1)].at - place_))
                    pick = k;
                else if (marks_[k & (maxMarks - 1)].at < place_)
                    break;
            }
            if (markCount_ < 3)
                break;
            const auto& mark = marks_[pick & (maxMarks - 1)];
            const auto left = (float) (mark.at - marks_[(pick - 1) & (maxMarks - 1)].at), right = (float) (marks_[(pick + 1) & (maxMarks - 1)].at - mark.at);
            const auto ratio = mark.voiced ? dsp::clamp (ratioAt (mark.at), 0.25f, 4.0f) : 1.0f;
            grain (mark.at, place_, left, right, mark.voiced ? thin : 1.0f, 1.0f / std::sqrt (ratio));
            if (mark.voiced)
            {
                const auto step = (double) (right / ratio);
                place_ += step;
                // 고칠 것이 없으면 (1 센트 안) 조각을 원래 자리로 조금씩 되돌린다: 그대로 두면 원래 소리와 똑같아진다
                if (std::abs (ratio - 1.0f) < 6.0e-4f)
                    place_ += std::clamp (mark.at + (double) right - place_, -0.02 * step, 0.02 * step);
            }
            else // 음이 아닌 곳은 제자리로 돌아온다 (자음이 밀리지 않게)
                place_ = marks_[(pick + 1) & (maxMarks - 1)].at;
        }
        // 3) 다 모인 소리 내보내기
        for (int i = 0; i < m; ++i)
        {
            const auto t = start + i - late;
            auto& o = out_[(size_t) (t & mask_)];
            const auto dry = in_[(size_t) (t & mask_)];
            x[i] = dry + (o - dry) * s.mix;
            o = 0.0f;
        }
    }

    void grain (double from, double to, float left, float right, float thin, float gain) noexcept
    {
        const auto l = left / thin, r = right / thin;
        const auto begin = (int) std::ceil (to - (double) l), end = (int) std::floor (to + (double) r);
        const auto g = gain * std::sqrt (thin);
        const auto wl = dsp::pi / l, wr = dsp::pi / r;
        for (int t = begin; t <= end; ++t)
        {
            const auto u = (float) ((double) t - to);
            const auto w = 0.5f + 0.5f * std::cos (u < 0.0f ? u * wl : u * wr);
            out_[(size_t) (t & mask_)] += g * w * read (from + (double) (u * thin));
        }
    }

    /** 그때 옮길 배수 (잰 값 사이를 곧게 잇는다) */
    float ratioAt (double at) const noexcept
    {
        if (pathCount_ == 0)
            return ratio_;
        const auto oldest = std::max (0, pathCount_ - maxPath + 1);
        for (int k = pathCount_ - 1; k > oldest; --k)
        {
            const auto &b = path_[k & (maxPath - 1)], &a = path_[(k - 1) & (maxPath - 1)];
            if (at >= b.at)
                return std::exp2 (b.octaves);
            if (at >= a.at)
                return std::exp2 (a.octaves + (b.octaves - a.octaves) * (float) ((at - a.at) / std::max (1.0, b.at - a.at)));
        }
        return std::exp2 (path_[oldest & (maxPath - 1)].octaves);
    }

    void addMark (double at, float period, bool voiced) noexcept
    {
        marks_[markCount_ & (maxMarks - 1)] = { at, period, voiced };
        ++markCount_;
        if (markCount_ == 1 << 28)
            markCount_ -= (1 << 28) - maxMarks;
    }

    //==========================================================================
    /** 연주용: 읽는 자리를 ratio 배로 움직이고, 끝에 닿으면 한 주기를 건너뛴다 */
    void splice (float* x, int start, int m, const Settings& s) noexcept
    {
        const auto near = 24.0, middle = 0.003 * (double) rate_;
        if (first_)
        {
            first_ = false;
            head_ = (double) start - middle;
            fade_ = 0.0f;
        }
        const auto period = voiced_ && period_ > 0.0f ? (double) period_ : 0.005 * (double) rate_;
        const auto fadeStep = 1.0f / (float) std::max (24.0, std::min (0.5 * period, 0.004 * (double) rate_));
        const auto ratio = (double) dsp::clamp (voiced_ ? ratio_ : (std::abs (s.shift) > 0.01f ? ratio_ : 1.0f), 0.25f, 4.0f);
        for (int i = 0; i < m; ++i)
        {
            const auto t = (double) (start + i);
            const auto behind = t - head_;
            if (fade_ <= 0.0f)
            {
                double jump = 0.0;
                if (behind < near + 8.0 * std::max (0.0, ratio - 1.0) / (double) fadeStep)
                    jump = -period;
                else if (behind > near + middle + 1.35 * period)
                    jump = period;
                if (jump != 0.0)
                {
                    // 건너뛸 거리를 그 자리의 소리에서 다시 잰다 (높은 배음까지 맞물리게)
                    if (voiced_)
                        jump = repeatAfter (std::min (head_, t - 0.52 * period - 4.0 - std::max (0.0, 1.1 * jump)), jump, 0.03f);
                    old_ = head_;
                    head_ += jump;
                    fade_ = 1.0f;
                }
            }
            auto y = read (std::min (head_, t - 3.0));
            if (fade_ > 0.0f)
            {
                const auto w = 0.5f - 0.5f * std::cos (dsp::pi * (1.0f - fade_));
                y = y * w + read (std::min (old_, t - 3.0)) * (1.0f - w);
                old_ += ratio;
                fade_ -= fadeStep;
            }
            head_ += ratio;
            const auto dry = in_[(size_t) ((start + i - (int) middle) & mask_)];
            x[i] = dry + (y - dry) * s.mix;
        }
    }

    void rewind() noexcept
    {
        const auto back = (now_ / (mask_ + 1) - 4) * (mask_ + 1);
        now_ -= back;
        place_ -= back;
        head_ -= back;
        old_ -= back;
        for (auto& k : marks_)
            k.at -= back;
        for (auto& k : path_)
            k.at -= back;
    }

    static constexpr int maxMarks = 256, maxPath = 64;
    struct Step { double at = 0.0; float octaves = 0.0f; };
    Step path_[maxPath];
    int pathCount_ = 0;
    struct Mark { double at = 0.0; float period = 0.0f; bool voiced = false; };
    float rate_ = 48000.0f, period_ = 0.0f, correction_ = 0.0f, slow_ = 0.0f, ratio_ = 1.0f, silent_ = 0.0f, fade_ = 0.0f, waiting_ = 0.0f;
    int longest_ = 667, mask_ = 0, now_ = 0, hop_ = 256, sinceFind_ = 0, note_ = -1, markCount_ = 0;
    bool voiced_ = false, first_ = true, wasLive_ = false;
    double place_ = 0.0, head_ = 0.0, old_ = 0.0;
    std::vector<float> in_, out_;
    Mark marks_[maxMarks];
    Finder finder_;
};

} // namespace pd::tune
