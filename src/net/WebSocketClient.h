#pragma once
#include "Wire.h"
#include <atomic>
#include <mutex>
#include <optional>

namespace pd::net
{

/** WebSocket 의 손님 쪽 (RFC 6455). 글자 덩이만 주고받는다. 받기는 한 스레드에서, 보내기와 닫기는 아무 데서나. */
class WebSocketClient
{
public:
    struct Address
    {
        juce::String host, path;
        int port = 443;
        bool secure = true;
        /** wss://host[:port]/path · ws://… */
        static std::optional<Address> parse (const juce::String& url);
    };

    /** 잇고 인사까지 마친다 (기다린다). 서버가 WebSocket 이 아닌 답을 하면 status() 에 그 번호 */
    bool open (const juce::String& url, const juce::StringArray& headers, int timeoutMs);
    int status() const { return status_; }

    /** 글자 한 덩이를 기다린다. 끊겼으면 nullopt (closeCode) */
    std::optional<juce::String> receive();
    bool send (const juce::String& text);
    /** 인사하고 닫는다. receive 는 곧 nullopt 로 돌아온다. 안드로이드에서는 메시지 스레드에서 부르지 말 것 (시스템이 막는다) */
    void close (int code = 1000);
    /** 서버가 보낸 닫는 까닭. 인사 없이 끊겼으면 1006 */
    int closeCode() const { return closeCode_; }

    static juce::String acceptFor (const juce::String& key); // 시험에서도 본다
    static constexpr int largest = 8 * 1024 * 1024;          // 이보다 큰 덩이가 오면 끊는다

private:
    enum class Kind { more = 0, text = 1, binary = 2, close = 8, ping = 9, pong = 10 };
    bool take (void* to, int size); // 꼭 이만큼 읽는다
    bool sendFrame (Kind, const void*, size_t);

    std::shared_ptr<Wire> wire() const;
    mutable std::mutex lock_, sending_;
    std::shared_ptr<Wire> wire_;
    std::atomic<bool> closing_ { false };
    juce::HeapBlock<char> buffer_ { 16384 };
    int from_ = 0, have_ = 0;
    int status_ = 0;
    std::atomic<int> closeCode_ { 1006 };
};

} // namespace pd::net
