#pragma once

#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

/** 조각 업데이트: 새 APK 를 통째로 받지 않는다.

    앱에는 악기 소리 · 모델처럼 크고 판이 바뀌어도 그대로인 파일이 많다. CI(tools/apk_delta.py)는 새 APK 에서 앞 판과 똑같은 큰 파일의
    자리(parts)를 적고, 나머지 바이트만 gzip 으로 묶어 함께 올린다. 앱은 그 작은 파일만 받고, 빠진 자리는 지금 설치된 APK 에서 베껴
    새 APK 를 똑같이 만든다. 마지막에 SHA-256 이 다르면 버리고 예전처럼 통째로 받는다. */
namespace pd::updater
{

struct Delta
{
    /** 새 APK 의 [at, at + size) 는 설치된 APK 에도 있는 파일의 (압축된 그대로의) 내용 */
    struct Part
    {
        juce::int64 at = 0, size = 0;
        juce::uint32 crc = 0;
    };
    juce::String url;
    juce::int64 size = 0; // 받을 크기
    std::vector<Part> parts;

    bool isValid (juce::int64 apkSize) const;
};

/** 설치된 APK 안에서 조각마다의 자리. 하나라도 없으면 빈 목록 (그러면 통째로 받는다). */
std::vector<juce::int64> locateParts (const Delta&, const juce::File& installedApk);

/** 조각과 받은 것을 이어 새 APK 를 만든다. changed 는 gzip 으로 묶은 '바뀐 부분'. */
bool assemble (const Delta&, const std::vector<juce::int64>& where, const juce::File& installedApk, juce::InputStream& changed,
               const juce::File& dest, juce::int64 apkSize, const std::function<void (float)>& progress,
               const std::function<bool()>& shouldStop, juce::String& error);

/** 파일의 SHA-256 (소문자 16진수) */
juce::String sha256Of (const juce::File&);

} // namespace pd::updater
