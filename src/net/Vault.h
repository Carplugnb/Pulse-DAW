#pragma once
#include <juce_core/juce_core.h>

/** 남이 보면 안 되는 글(AI 서비스의 키 · 로그인 토큰)을 두는 파일. 안드로이드에서는 시스템 키스토어의 열쇠로 잠근다 (PulseVault.java),
    데스크톱(시험용)에서는 이 사용자만 읽는 파일이다. 어느 쪽이든 앱만 읽는 폴더에 두고, 구글 백업에서 뺀다 (android/res/xml/backup_rules.xml). */
namespace pd::net::vault
{
/** 메시지 스레드에서 미리 한 번: 다른 스레드에서는 앱의 자바 클래스를 찾을 수 없다 */
void prepare();
/** 다 쓴 뒤에 바꿔 놓는다 (쓰다 꺼져도 앞의 것이 남는다). 잠그지 못하면 쓰지 않고 false */
bool write (const juce::File&, const juce::String& text);
/** 없거나 열 수 없으면 빈 글자 */
juce::String read (const juce::File&);
} // namespace pd::net::vault
