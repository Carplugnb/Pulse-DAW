#pragma once

#include "Endpoint.h"
#include <shared_mutex>

namespace pd::ai
{

/** 같은 네트워크 안에서 바로 붙는 길: 작은 HTTP 서버 (중계 서버 없이). 같은 Wi-Fi 의 컴퓨터에서 Claude Code 같은 것이 쓴다.
    암호화하지 않으므로 믿는 네트워크에서만. 주소에 비밀이 들어 있고, 브라우저가 부른 것(Origin 이 있는 것)은 받지 않는다. */
class NearbyServer : private juce::Thread
{
public:
    /** 포트가 이미 쓰이고 있으면 다음 것을 열 개까지 */
    NearbyServer (Endpoint&, juce::String secret, int firstPort = 8737);
    ~NearbyServer() override;

    /** 열지 못했으면 0 */
    int port() const { return port_; }
    /** http://192.168.0.12:8737/mcp/비밀. 네트워크에 붙어 있지 않으면 빈 글자 */
    juce::String address() const;
    /** 이 기기의 주소 (Wi-Fi 의 것이 먼저). 없으면 빈 글자 */
    static juce::String thisDevice();

private:
    /** 연결을 받는 스레드들이 함께 쥐는 것: 서버가 없어진 뒤에는 손대지 않게 */
    struct Gate
    {
        std::shared_mutex lock;
        Endpoint* endpoint = nullptr;
        juce::String path;
        std::atomic<int> busy { 0 };
    };
    void run() override;
    static void serve (const std::shared_ptr<Gate>&, juce::StreamingSocket&);

    std::shared_ptr<Gate> gate_ = std::make_shared<Gate>();
    juce::StreamingSocket socket_;
    int port_ = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NearbyServer)
};

} // namespace pd::ai
