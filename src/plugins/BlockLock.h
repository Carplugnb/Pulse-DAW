#pragma once
#include <juce_core/juce_core.h>

namespace pd
{
/** 한 블록의 소리를 만드는 동안 잡는 자물쇠.
    재생 중에는 기다리지 않는다: 못 잡았으면(held() == false) 그 블록을 조용히 지나간다. 파일로 뽑을 때는 기다린다: 지나간 블록에서
    시작하는 음은 통째로 빠지기 때문에. (맞은편은 바꿔 끼우는 순간만 잡는다) */
template <typename Lock>
class BlockLock
{
public:
    BlockLock (const Lock& lock, bool offline) noexcept
        : lock_ (lock), held_ (offline || lock.tryEnter())
    {
        if (offline)
            lock_.enter();
    }
    ~BlockLock() noexcept
    {
        if (held_)
            lock_.exit();
    }
    bool held() const noexcept { return held_; }

private:
    const Lock& lock_;
    const bool held_;

    JUCE_DECLARE_NON_COPYABLE (BlockLock)
};
} // namespace pd
