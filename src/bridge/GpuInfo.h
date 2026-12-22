#pragma once

#include <juce_core/juce_core.h>
#include <cstdint>

namespace pd::bridge
{
/** 이 기기 GPU (Vulkan). Windows 플러그인 화면(Direct3D 11 · Direct2D)을 어느 DXVK 로 그릴지 고르는 데 쓴다. */
struct GpuInfo
{
    bool found = false;          // Vulkan 장치가 있다
    juce::String name;           // "Mali-G720-Immortalis MC12"
    juce::String driver;         // "ARM proprietary v1.r49p1-…"
    std::uint32_t version = 0;   // Vulkan 판 (장치)
    bool robustness2 = false;    // VK_EXT_robustness2 의 nullDescriptor · robustBufferAccess2
    juce::StringArray lacks;     // D3D11 이 찾는데 드라이버에 없는 것 (Vortek 이 있는 척해 준다. 문제 찾기용)

    /** 고를 DXVK: "2.4.1", "1.10.3", 못 쓰면 빈 문자열.
        DXVK 2 는 Vulkan 1.3 과 VK_EXT_robustness2 가 없으면 장치를 만들지 못한다. Mali (미디어텍 · 구글 텐서 · 삼성 일부) 드라이버에는
        그 확장이 없어서 GPU 로 그리는 플러그인 화면이 통째로 비었다. 1.10.3 은 Vulkan 1.1 이면 된다. */
    juce::String dxvk() const;
    juce::String describe() const;
};

/** 처음 한 번만 묻고 기억한다 (수십 ms). 아무 스레드에서나. */
const GpuInfo& gpuInfo();
} // namespace pd::bridge
