# Winlator X 서버 · Vortek (Wine 플러그인 화면용)

Pulse 는 Windows 플러그인(Wine + Box64)의 자체 화면을 앱 안에 띄우려고 Winlator 의 일부를 가져다 쓴다.

- 출처: https://github.com/brunodev85/winlator (커밋 `21fb449e9792825dfbaa220c307c0da7f18d074d`, 2026-12-10)
- 라이선스: LGPL-2.1 (`LICENSE`). Pulse(GPL-3.0-or-later)와 함께 쓸 수 있다.
  `native/libadrenotools` 는 BSD-2-Clause (`native/libadrenotools/LICENSE`).

## 무엇을 가져왔나

| 자리 | 내용 |
|---|---|
| `java/com/winlator/xserver`, `xconnector`, `renderer`, `math`, `widget/XServerView` | 자바로 된 X 서버와 GL 화면 |
| `java/com/winlator/xenvironment/components/{XServer,VortekRenderer}Component` | 소켓을 열고 요청을 받는 부분 |
| `native/winlator` | X 서버의 네이티브 부분 (epoll 소켓, 하드웨어 버퍼) |
| `native/vortekrenderer` | Vortek 서버: Wine 의 Vulkan 호출을 받아 기기 Vulkan 드라이버로 |
| `native/libadrenotools` | Vortek 서버가 쓰는 드라이버 열기 도우미 (시스템 드라이버만 쓴다) |
| `vortek-client` | Vortek 클라이언트 ICD (arm64 glibc, Wine 런타임 묶음에 들어간다: `tools/make_wine_runtime.sh`) |

## 고친 곳 (Pulse)

- 키워 보기 (`GLRenderer.setZoom` · `panBy` · `toScreen`): 작은 화면에서 플러그인 화면의 일부만 크게 그린다. 손가락 자리도 그에 맞춘다.

- 소켓: `@` 로 시작하는 이름은 추상 소켓 (안드로이드 앱에는 `/tmp` 가 없다). X 는 `@/tmp/.X11-unix/X37`
  (libxcb 가 먼저 찾는 추상 이름), Vortek 은 `@pulse.vortek` (클라이언트는 `VORTEK_SERVER_PATH` 환경 변수).
- MIT-SHM · GLX 확장은 알리지 않는다 (SysV 공유 메모리는 앱에서 막힐 수 있고, GLX 렌더러는 싣지 않는다).
- `GLRenderer.setContentRegion`: X 화면 왼쪽 위의 플러그인 창 자리만 보여 준다. `readFrame`: 시험용 화면 읽기.
- 화면(GL)이 아직 없거나 떼어졌을 때도 자원 정리가 되게 (`XServer.runOnRenderThread`, `XServerView.cleanUp`).
- 화면을 나중에 붙이거나 뗐다 다시 붙여도 보이게: 붙을 때 그릴 창 목록을 새로 만들고 (`GLRenderer.onSurfaceCreated`),
  GL 컨텍스트가 바뀌면 예전 텍스처 · 셰이더 · 버퍼 번호를 버린다 (`GLContextEpoch`). 원래 Winlator 는 화면을 먼저 만들고 떼지 않는다.
- 앱 화면의 OpenGL 보다 위에 (`XServerView`: `setZOrderMediaOverlay`).
- GPU 로 그린 자식 창: 새 프레임마다 화면을 다시 그리고 (`Drawable.forceUpdate`), 겉창 크기가 바뀌어도 이어지고, 여럿이어도 되고,
  없어진 창은 까맣게 남지 않는다 (`ChildDrawable` 은 그림 대신 창 번호를 적는다).
- 플러그인이 띄운 대화 상자 · 메뉴가 보기 칸 밖으로 나가면 그동안만 칸을 넓히고, 플러그인이 제 크기를 바꾸면 따라간다 (`GLRenderer.updateShownRegion`).
- 올리는 동안 창에 새로 그려진 부분이 빠지지 않게 (`Texture.updateFromDrawable`), 창을 닫을 때마다 그림 버퍼가 남지 않게 (`gpu_image.c`).
- Mali(미디어텍 · 구글 텐서 · 삼성 일부): 드라이버에 `VK_EXT_robustness2` 가 없어 DXVK 2 가 장치를 못 만든다. 앱이 1.10.3 을 고르고
  (`src/bridge/GpuInfo.h`), Vortek 은 1.10.3 이 Direct3D 기능 수준 10_0 이상을 주는 데 찾는 것(`geometryStreams` 등)을 있다고 답한다
  (`vulkan_helper.c`. 장치를 만들 때는 드라이버에 있는 것만 켠다).
- 드라이버가 거절한 것을 기기 로그에 남긴다 (`adb logcat -s PulseVortek`): 화면이 비어 있을 때 까닭을 알 수 있게 (`logDriver`, `LOG_IF_REFUSED`).
- 프레임을 다 그린 뒤에 보여 준다 (`xwindow_swapchain.c`): 창 그림으로 베끼는 일이 끝나기를 기다렸다가(길어야 1초) 화면에 올리고,
  기다릴 단계 · 이미지 배치 · 다른 GPU 문맥으로 넘기는 표시를 바로잡았다. 창 크기가 바뀐 사이의 프레임도 버리지 않고 맞춰 보여 준다.
- Vulkan 이 정한 대로 (검증 레이어로 확인): 큐는 한 번에 한 스레드만 (`queueMutex`), 제출 전에 펜스를 되돌리고, 앱 쪽에 없는
  배치(`PRESENT_SRC`)는 바꿔 넘기고(`shownLayout`), 빠진 배열은 0 으로 채운다(`FILL_ARRAY`: 정점 간격에 쓰레기 값이 갔다).
- 기다리다 멈추는 일이 없게: 답할 수 없는 요청에도 꼭 답하고(`XClientRequestHandler.answerUnsupported`, `sendFd`), 서버 쪽 스레드가 끝나면
  플러그인 쪽도 풀어 주고(`RING_STATUS_EXIT`), 신호로 끊긴 소켓 호출을 다시 부른다(EINTR). 장치를 잃어도 요청은 계속 받는다.
- 플러그인이 끝나거나 죽으면 그 GPU 장치 · 메모리 · 스왑체인을 돌려준다 (`releaseVkDevice`, `releaseAllVkDevices`).
- 쉬는 동안 덜 깨어난다: 2초쯤 요청이 없으면 고리 버퍼를 4 ms 마다 본다 (`events.h`).
- Winlator 액티비티 · 설정 창 · androidx 대신 작은 대역 (`XServerDisplayActivity`, `contentdialog`, `androidx/...`).
- 새 NDK 에서 빠진 헤더 포함 (`time.h`, `string.h`), 쓰지 않는 `wine_registry_editor.c` 는 뺐다.

앱 쪽 연결: `android/java-windows/com/pocketdaw/app/WinScreen.java`, `src/bridge/WinScreen.{h,cpp}`, `src/bridge/RemoteEditor.h`.
