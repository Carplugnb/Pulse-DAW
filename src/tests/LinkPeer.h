#pragma once
#include <memory>

namespace pd::test
{

/** 시험용 상대 앱 (Ableton Link 로 연결되는 다른 앱 하나). 때는 juce::Time::getMillisecondCounterHiRes() 로 적는다. */
class LinkPeer
{
public:
    explicit LinkPeer (double bpm);
    ~LinkPeer();

    void enable (bool);
    int peers() const;
    double tempo() const;
    void setTempo (double bpm);
    bool isPlaying() const;
    void setPlaying (bool);
    /** 그때 상대의 마디 안 자리 (박) */
    double phaseAt (double ms, double beatsPerBar) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pd::test
