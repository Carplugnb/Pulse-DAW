#pragma once

namespace pd
{
namespace test { struct Checker; }

/** 화면이 붙잡은 조절기(ParamRef)는 이펙트를 지운 뒤에도 살아 있고, 놓으면 그 이펙트가 치워지는지.
    PD_SELFTEST_ONLY=lifetime */
void selfTestParamLifetime (test::Checker&);
/** 뒤에서 하는 일을 차례가 오기 전에 그만두면 줄에서 빠진 다음에 지워지는지 */
void selfTestWaitingJobs (test::Checker&);
} // namespace pd
