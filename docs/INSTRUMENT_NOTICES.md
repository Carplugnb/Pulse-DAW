# 악기 라이선스 고지

Pulse는 완전 무료 앱이다. 그래도 샘플 라이브러리는 만든 이가 정한 조건이 있으므로,
사용자가 **처음 그 악기를 불러올 때**와 **렌더링(내보내기)할 때** 쓰인 악기의 고지를 보여 준다.

## 언제 보여 주나 (`src/ui/LicenceNotices.h`)

1. **처음 불러올 때**: 어떤 악기나 라이브러리 묶음(pack)을 이 기기에서 처음 고르면 화면 아래에 한 줄로 한 번 알린다
   ("처음 쓰는 악기예요: VitaRM (GPLv3)" · '고지 보기'). 하던 일을 가로막지 않고, 따라 하기 중에는 끝난 뒤에 알린다.
2. **렌더링할 때**: 내보내기 시트 아래에 "이 곡에 쓰인 악기" 목록과 각 고지를 접어서 보여 준다.
   샘플 라이브러리를 쓴 곡이면 내보내기 직전에 한 줄로 알린다 ("VPO 샘플이 쓰였어요 · 고지 보기").
3. **언제든**: Pulse Orchestra 화면의 '고지' 단추, 설정 → 정보 → 오픈소스 목록.

구현: 처음 쓰는 악기는 `MainComponent::checkFirstUseNotices` (1초마다, 다른 시트 · 따라 하기 · 알림이 없을 때), 내보내기는 `ExportPage`의
'이 곡에 쓰인 악기' 줄과 '고지 보기'. 고지 목록은 `notices::forSession` (트랙 악기 기준, 같은 것은 한 번).

## 고지문을 어디서 가져오나

- 라이브러리 묶음: `pd::orchestra::findPack (packId)->notice` (`src/plugins/orchestra/OrchestraLibrary.cpp`)
- 샘플 엔진: `pd::orchestra::engineNotice()`
- 트랙 악기가 쓰는 묶음: Pulse Orchestra면 `OrchestraProcessor::instrument().packId`
  (`articulations::sourceFor`처럼 `WrappedProcessor::inner()`를 `orchestra::OrchestraProcessor`로 바꿔 본다)
- 내장 신스: `BuiltInPlugin::licence` (`src/plugins/BuiltIns.cpp`)

## 고지 내용 요약

| 악기 | 무엇 | 라이선스 | 사용자에게 알릴 것 |
|---|---|---|---|
| Pulse Orchestra · VSCO | VSCO 2 Community Edition (Versilian Studios) | CC0 1.0 | 의무 없음. 만든 이 표기 |
| Pulse Orchestra · VPO | Virtual Playing Orchestra 3 (Paul Battersby) | 무료, 재배포는 무료로만 + 출처 | 음악은 자유(상업 포함, 표기 의무 없음). 라이브러리 재배포·판매 조건, 원본 샘플 출처 목록 |
| Pulse Orchestra · 가져온 SFZ | 사용자가 넣은 라이브러리 | 라이브러리마다 | 각 폴더의 license 파일을 따르라는 안내 |
| Pulse Orchestra 엔진 | sfizz + Abseil·pugixml 등 | BSD-2 (+ Apache-2.0·MIT 등) | 앱 정보의 오픈소스 목록 |
| Dexed / OB-Xf / VitaRM (Vital 소스 포크) | 신스 코드 | GPLv3 | 만든 소리는 사용자 것. 앱 정보의 오픈소스 목록 |

VPO의 원본 샘플 출처(고지문에 그대로 들어 있음): Sonatina Symphonic Orchestra (CC Sampling Plus 1.0),
Mattias Westlund 추가 샘플 (CC BY-SA 3.0), No Budget Orchestra (CC BY-SA 4.0), VSCO 2 CE (CC0),
University of Iowa EMS (제한 없음), stamperadam (CC0), Philharmonia Orchestra (작품에는 자유, 샘플 그대로 재배포·판매 금지).

## 배포 원칙

- Pulse는 샘플 라이브러리를 APK·업데이트 서버(R2)에 넣어 배포하지 않는다.
- VSCO 2 CE(CC0)는 앱이 원래 배포처(GitHub)에서 직접 받는다.
- VPO는 Philharmonia 샘플 조건 때문에 앱이 대신 받거나 다시 올리지 않는다. 사용자가 virtualplaying.com에서 받은 zip을 가져온다.
