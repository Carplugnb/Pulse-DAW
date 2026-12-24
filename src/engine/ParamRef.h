#pragma once
#include <tracktion_engine/tracktion_engine.h>
#include <utility>

namespace pd
{
namespace te = tracktion;

/** 조절기(파라미터)를 붙잡아 두는 손. 그 플러그인도 함께 붙잡는다.
    엔진은 트랙에서 뺀 플러그인을 1초마다 치우는데, 조절기는 지워지면서 제 플러그인을 만진다. 화면의 손잡이처럼 조절기만 붙잡고 있으면
    이미 지워진 플러그인을 읽었다 (이펙트를 뺄 때 어쩌다 앱이 꺼질 수 있었다). 오래 붙잡는 곳은 조절기가 없어졌을 때 놓아야 한다:
    그때까지 플러그인이 살아 있다. */
class ParamRef
{
public:
    ParamRef() = default;
    ParamRef (std::nullptr_t) {}
    ParamRef (te::AutomatableParameter* p) : plugin_ (p != nullptr ? p->getPlugin() : nullptr), param_ (p) {}
    ParamRef (const ParamRef&) = default;
    ParamRef (ParamRef&&) = default;
    ~ParamRef() = default; // 뒤에 적은 것부터: 조절기를 놓은 다음 플러그인을 놓는다
    ParamRef& operator= (ParamRef other) noexcept
    {
        std::swap (param_, other.param_);
        std::swap (plugin_, other.plugin_);
        return *this;
    }

    te::AutomatableParameter* get() const noexcept { return param_.get(); }
    te::AutomatableParameter* operator->() const noexcept { return param_.get(); }
    te::AutomatableParameter& operator*() const noexcept { return *param_; }
    bool operator== (const te::AutomatableParameter* p) const noexcept { return param_.get() == p; }
    bool operator== (std::nullptr_t) const noexcept { return param_ == nullptr; }

private:
    te::Plugin::Ptr plugin_;
    te::AutomatableParameter::Ptr param_;
};
} // namespace pd
