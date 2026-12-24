# Ableton Link (기기끼리 빠르기 · 박자 맞추기)

- 가져온 곳: https://github.com/Ableton/link, 태그 `Link-4.1.1` (`5ba907ae027a8c2ec8824463e37296dcefc5e9be`)
- 라이선스: GPL-2.0-or-later (`LICENSE.md`, `GNU-GPL-v2.0.md`). 닫힌 소스 앱에 넣으려면 Ableton 과 따로 계약해야 한다 (link-devs@ableton.com).
- `asio/`: 그 저장소의 하위 모듈 asio-standalone (`8806a6803cde7054c3049d3666d3ec36786568c5`), Boost Software License 1.0 (`asio/LICENSE_1_0.txt`)
- 헤더만 있는 라이브러리라 리눅스 · 안드로이드에서 `ableton/Link.hpp` 가 실제로 읽는 헤더만 골라 넣었다 (`g++ -M`). 내용은 고치지 않았다.
- 쓰는 곳: `src/engine/LinkSync.cpp`
