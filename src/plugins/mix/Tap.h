#pragma once

#include <array>
#include <atomic>

namespace pd::mix
{

/** 소리 스레드가 지나가는 소리를 놓아두면 화면이 읽어 간다 (양쪽을 더한 마지막 8192표본). 보는 화면이 있을 때만 적는다. */
class Tap
{
public:
    static constexpr int size = 1 << 13;

    void push (const float* l, const float* r, int n) noexcept
    {
        if (watchers_.load (std::memory_order_relaxed) <= 0)
            return;
        auto at = at_.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
            data_[(size_t) (at++ & (size - 1))].store (0.5f * (l[i] + r[i]), std::memory_order_relaxed);
        at_.store (at, std::memory_order_release);
    }
    /** 마지막 n 표본. 그동안 새로 들어온 것이 없으면 false */
    bool read (float* out, int n, unsigned& seen) const noexcept
    {
        const auto at = at_.load (std::memory_order_acquire);
        const auto fresh = at != seen;
        seen = at;
        for (int i = 0; i < n; ++i)
            out[i] = data_[(size_t) ((at - (unsigned) n + (unsigned) i) & (size - 1))].load (std::memory_order_relaxed);
        return fresh;
    }
    void watch (bool on) noexcept { watchers_.fetch_add (on ? 1 : -1, std::memory_order_relaxed); }

private:
    std::array<std::atomic<float>, size> data_ {};
    std::atomic<unsigned> at_ { 0 };
    std::atomic<int> watchers_ { 0 };
};

} // namespace pd::mix
