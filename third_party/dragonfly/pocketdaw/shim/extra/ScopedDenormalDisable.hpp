// PocketDAW: 디노멀 처리는 호스트(WrappedProcessor의 juce::ScopedNoDenormals)가 이미 하므로 빈 껍데기로 둔다.
#pragma once

struct ScopedDenormalDisable
{
    ScopedDenormalDisable() noexcept {}
};
