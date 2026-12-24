#pragma once

namespace pd
{
namespace test { struct Checker; }

/** 막 연 곡을 바로 내보내도 한참 뒤에 내보낸 것과 같은 소리가 나는지: 앱에 든 악기마다 음 둘. 소리를 덜 읽은 채 지나가거나
    음이 빠지면 안 된다. PD_SELFTEST_ONLY=export, PD_REPEAT=번 */
void selfTestColdExport (test::Checker&);
} // namespace pd
