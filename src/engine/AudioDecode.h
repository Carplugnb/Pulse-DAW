#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

/** 어떤 소리 파일이든 곡에 넣을 수 있는 WAV 로 푼다. 노래 한 곡에 몇 초가 걸릴 수 있으니 뒤의 스레드에서 부른다.

    압축 파일을 그대로 두지 않는 까닭: 엔진이 따로 풀어 두는 과정(프록시)을 거쳐야 해서 재생 · 내보내기가 늦거나 멈출 수 있고,
    폰에서는 매번 푸는 것보다 메모리에 바로 얹히는 WAV 가 가볍다. */
namespace pd::audiofiles
{

/** 이름만 보고: 소리가 든 파일인지 (WAV · AIFF · MP3 · FLAC · OGG, 이 기기가 풀 수 있으면 휴대폰 녹음 · 동영상도) */
bool looksLikeAudio (const juce::String& fileName);

/** 읽을 수 있는 형식을 사람에게 알려 줄 말 ("WAV · AIFF · MP3 · FLAC · OGG · M4A · 동영상") */
juce::String supportedFormats();

/** WAV · AIFF 면 source 그대로. 아니면 folder 안에 WAV 로 풀어 그 파일을 준다. 못 풀면 빈 File 과 까닭. */
juce::File playable (const juce::File& source, const juce::File& folder, juce::String& error);

} // namespace pd::audiofiles
