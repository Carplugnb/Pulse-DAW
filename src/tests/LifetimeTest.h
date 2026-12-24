#pragma once

namespace pd
{
namespace test { struct Checker; }

/** 화면이 붙잡은 조절기(ParamRef)는 이펙트를 지운 뒤에도 살아 있고, 놓으면 그 이펙트가 치워지는지.
    PD_SELFTEST_ONLY=lifetime */
void selfTestParamLifetime (test::Checker&);
} // namespace pd
