# WORLD (음성 분석)

노래하는 트랙(`src/plugins/voice`)이 받아 온 목소리의 녹음을 '굵기 · 숨 · 음높이' 로 나눌 때 쓴다.

- 출처: https://github.com/mmorise/World (커밋 `c794856b537758a3d300757db2e5e31685a822c2`, 2026-10-09)
- 라이선스: 수정 BSD (`LICENSE.txt`, M. Morise)
- 가져온 것: 분석에 드는 파일만 (Harvest · DIO · StoneMask · CheapTrick · D4C 와 공통 함수). 고친 곳 없음.
- 다시 소리로 만드는 쪽은 쓰지 않는다: `src/plugins/voice/Vocoder.h` 가 직접 한다.
