#pragma once
// PocketDAW: 호스트(JUCE)가 이미 ScopedNoDenormals로 감싸 부르므로 아무것도 하지 않는다.
struct ScopedDenormalDisable { ScopedDenormalDisable() noexcept {} };
