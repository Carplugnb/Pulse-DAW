# 메모리와 GPU (2026-12-19)

## 어디에 메모리가 드나

기기 시나리오 2 가 `memory (...)` 줄로 앱과 자식 프로세스(Wine · Box64) 마다 PSS 를 적는다
(`DeviceScenario::logMemory`: 플러그인을 띄운 뒤 · 화면을 연 뒤 · 닫은 뒤). 숫자를 보고 다음 일을 고른다.

짐작 (측정 전): 가장 큰 것은 브리지로 띄운 플러그인 하나마다 도는 Wine 프로세스(Box64 + wineserver + explorer
를 같이 쓰고, 플러그인마다 PocketDAWBridge.exe 하나) 다.

## 이번에 넣은 것

- 시스템의 줄이기 요청(onTrimMemory)을 받는다 (`PocketSystem.watchMemory`). 받으면 다시 만들 수 있는 것을 버린다:
  이미지 캐시, 트랙 파형 캐시, (재생 중이 아니면) 오디오 파일 캐시 (`MainComponent::releaseMemory`).
- 6GB 미만 기기는 처음부터 오디오 파일 캐시를 파일당 6초 → 2초.
- Wine 화면:
  - X 서버는 처음 Wine 을 띄울 때 켠다. 창이 없으면 몇 MB.
  - 화면(GL)은 플러그인 화면을 볼 때만 그린다 (`WinScreen.setActive`).
  - 창 그림은 창 크기만큼, 창을 닫으면 사라진다.
- 브리지의 DXGI(JUCE 8 용 VBlank 대역)는 플러그인 화면을 처음 열 때만 띄운다. 예전에는 플러그인을 띄울 때마다 띄웠다.

## 다음 설계: 플러그인 여럿을 Wine 프로세스 하나에서

- 지금: 플러그인 하나 = 브리지 프로세스 하나 (공유 메모리 블록 하나, 명령 소켓 하나).
- 바꿀 것:
  - 같은 런타임의 브리지 프로세스 하나가 플러그인 여럿을 가진다.
  - 명령마다 `slot` 번호를 붙인다.
  - 오디오 블록은 slot 마다 따로 둔다 (지금 구조를 slot 수만큼).
  - 한 플러그인이 죽으면 같은 프로세스의 다른 플러그인도 같이 죽는다:
    - 처음 여는 플러그인은 따로 연다.
    - 문제없이 돈 플러그인만 합친다.
    - 사용자가 "따로 돌리기"를 고를 수 있게 한다.
- 기대: 두 번째 플러그인부터 Box64 · Wine 기본 메모리(수백 MB) 를 아낀다.
- 쓰지 않는 트랙 얼리기(자동 프리즈)와 같이 쓰면 얼린 트랙의 브리지 프로세스를 내려 둘 수도 있다.

## Exynos · Dimensity (Mali · Xclipse)

- 소리:
  - Box64 와 Wine 은 CPU(arm64)만 쓴다.
  - 칩과 상관없다.
- 플러그인 화면:
  - Wine(winex11)이 앱 안 X 서버에 창을 띄운다.
  - Direct3D 는 DXVK 가 Vulkan 으로 바꾼다.
  - Vulkan 은 Vortek 이 받아 기기의 시스템 Vulkan 드라이버로 그린다.
  - Vortek 은 Adreno 전용 드라이버를 쓰지 않는다 (`libvulkanPath` 없음 → `/system/lib64/libvulkan.so`).
  - 그래서 Mali(Dimensity · 예전 Exynos), Xclipse(새 Exynos), Adreno 모두 같은 길이다.
  - BCn 텍스처처럼 Mali 가 못 하는 것은 Vortek 이 대신 풀어 준다.
- 물러설 곳:
  - X 서버를 못 켜면 Wine 은 null 드라이버로 넘어가고 (`Graphics = x11,null`), 예전처럼 화면을 담아 보낸다.
  - Vulkan 이 없으면 DXVK 를 쓰지 않는다 (Wine 기본 wined3d).
  - 그래도 GPU 로만 그리는 플러그인은 비어 보일 수 있다. 그때는 "간단히 · 파라미터" 보기를 안내한다.

## 앱 화면의 GPU 그리기를 놓을 때 (2026-12-27)

앱은 화면을 JUCE 의 OpenGL 로 그린다 (`MainComponent::gl_`). 뒤로 갈 때 · 닫을 때 · GL 로 그리는 플러그인 화면이 뜰 때 놓는다.

- **놓는 일은 그리던 스레드가 한다** (`tools/patch_juce_opengl.py`). 원래 JUCE 는 화면 스레드에서 치우는데, 픽셀 8 (Mali G715) 에서 곡을 틀어 놓은 채
  닫으면 열두 번에 두 번 드라이버 안에서 멈추거나 꺼졌다. 까닭은 그 파일에 적었다.
- **창이 사라지기 전에 놓는다** (`MainComponent::setAway`, `App::suspended`). 앱이 아직 맨 앞이라 코어를 다 쓸 때다.
- 드라이버가 돌아오지 않으면 화면 스레드는 3초만 기다린다. 그동안 앱은 CPU 로 그리고, 돌아오면 다시 GPU 로 그린다.
- 앱을 닫는 일이 10초 안에 끝나지 않으면 프로세스를 끝낸다 (`src/engine/Leaving.h`). 곡은 그 전에 저장돼 있다.
- 시험: 시나리오 8 (떼었다 붙이기 60번 · 드라이버가 돌아오지 않는 척 · 뒤로 갔다 오기 40번) 과 10~99 (틀어 놓은 채 켜고 닫기. 짝수는 창이 사라질 때까지 그린다).
  컴퓨터에서는 `POCKETDAW_GPU_UI=1` 로 (Mesa 가 있어야 한다).
