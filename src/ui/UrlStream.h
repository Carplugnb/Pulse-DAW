#pragma once

#include <juce_core/juce_core.h>

namespace pd::ui
{
/** 파일 고르기 · 다른 앱에서 받은 주소를 연다.

    안드로이드 content:// 는 문서 API(ContentResolver)로 연다. JUCE 의 URL::createInputStream 은 content:// 를
    실제 경로로 풀 수 있으면 그 경로를 직접 열고 (앱에 권한이 없어 실패할 수 있다), 못 풀면 웹 주소로 열려다
    JNI 예외로 앱이 죽는다 (Google Drive · '공유' 로 받은 파일 등). 웹 주소(http · https)만 웹으로 연다. */
inline std::unique_ptr<juce::InputStream> openUrlStream (const juce::URL& url)
{
   #if JUCE_ANDROID
    if (url.getScheme() == "content")
    {
        if (auto doc = juce::AndroidDocument::fromDocument (url); doc.hasValue())
            if (auto in = doc.createInputStream())
                return in;
        // 문서 API 로 안 열리면 풀린 실제 경로를 시도한다 (예전 동작)
        if (url.isLocalFile())
            return url.getLocalFile().createInputStream();
        return {};
    }
   #endif
    if (url.getScheme() == "file" || url.isLocalFile())
        return url.getLocalFile().createInputStream();
    return url.createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress));
}
} // namespace pd::ui
