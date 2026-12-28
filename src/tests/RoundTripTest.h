#pragma once

namespace pd
{
namespace test { struct Checker; }

/** 저장했다가 다시 연 곡을 내보내면 저장하기 전과 똑같은 소리가 나는지 (손잡이를 모두 조금씩 돌려 놓고). PD_SELFTEST_ONLY=roundtrip */
void selfTestSavedSong (test::Checker&);

/** 무엇을 하든 되돌리기 한 번이면 곡이 그대로 돌아오고, 다시 하면 한 뒤의 곡이 되는지 (곡의 상태를 통째로 견준다). PD_SELFTEST_ONLY=undo */
void selfTestUndoExact (test::Checker&);

/** 얼린 트랙을 틀면 얼리기 전에 틀 때와 같은 소리인지 (내보내기는 얼린 파일을 쓰지 않으므로 진짜로 틀어서). PD_SELFTEST_ONLY=roundtrip */
void selfTestFrozenPlayback (test::Checker&);

/** 틀 때 들리는 것과 내보낸 파일이 같은지, 트랙마다: 빠르기가 서서히 변하고, 오토메이션이 있고, 녹음을 늘이고 옮기고 거꾸로 한 곡.
    PD_SELFTEST_ONLY=roundtrip */
void selfTestHearWhatYouExport (test::Checker&);
} // namespace pd
