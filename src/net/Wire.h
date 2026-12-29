#pragma once
#include <juce_core/juce_core.h>

namespace pd::net
{

/** 서버까지 이어진 길 하나 (TCP 위의 TLS). 읽기는 한 스레드, 쓰기는 다른 한 스레드에서. close 는 아무 데서나 불러도 되고, 읽던 것이 곧 돌아온다. */
class Wire
{
public:
    virtual ~Wire() = default;
    /** 적어도 한 바이트가 올 때까지 기다린다. 읽은 수, 끊겼으면 0 이하 */
    virtual int read (void* to, int most) = 0;
    virtual bool write (const void* data, int size) = 0;
    virtual void close() = 0;
    /** 이만큼 아무것도 오지 않으면 끊긴 것으로 본다 (0: 언제까지나 기다린다). 읽기를 시작하기 전에 */
    virtual void setSilence (int ms) = 0;

    /** 잇는다 (길어야 timeoutMs 쯤 기다린다). 못 이으면 nullptr */
    static std::shared_ptr<Wire> open (const juce::String& host, int port, bool secure, int timeoutMs);
    /** 이 기기에서 TLS 로 이을 수 있는지: 안드로이드는 시스템의 것을 쓴다. 데스크톱(시험용)에서는 평문만 */
    static bool canBeSecure();
    /** 메시지 스레드에서 미리 한 번: 다른 스레드에서는 앱의 자바 클래스를 찾을 수 없다 */
    static void prepare();
};

} // namespace pd::net
