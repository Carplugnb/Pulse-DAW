#pragma once

namespace pd
{
namespace test { struct Checker; }

/** 막 연 곡을 바로 내보내도 한참 뒤에 내보낸 것과 같은 소리가 나는지: 앱에 든 악기마다 음 둘. 소리를 덜 읽은 채 지나가거나
    음이 빠지면 안 된다. PD_SELFTEST_ONLY=export, PD_REPEAT=번 */
void selfTestColdExport (test::Checker&);

/** 순정 악기와 이펙트를 reset() 하면 새로 만든 것과 똑같은 소리가 나는지 (PD_ALL=1 이면 악기의 프리셋을 모두) */
void selfTestResetForgets (test::Checker&);

/** 같은 곡을 두 번 내보내면 똑같은 파일이 나오는지: 우리가 만든 악기와 이펙트마다. 그래야 트랙별로 나눠 뽑은 것을 합치면 곡과 같다 */
void selfTestSameExport (test::Checker&);

/** 트랙별로 나눠 뽑은 것을 모두 더하면 한 번에 뽑은 곡이 되는지 */
void selfTestStemsAddUp (test::Checker&);

/** 무엇을 하고 난 뒤든(통째로 내보내기 · 다른 샘플레이트 · 틀다 멈추기) 내보낸 소리는 같은지 */
void selfTestExportAfterAnything (test::Checker&);
} // namespace pd
