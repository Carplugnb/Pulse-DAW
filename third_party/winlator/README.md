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

- 소켓: `@` 로 시작하는 이름은 추상 소켓 (안드로이드 앱에는 `/tmp` 가 없다). X 는 `@/tmp/.X11-unix/X37`
  (libxcb 가 먼저 찾는 추상 이름), Vortek 은 `@pulse.vortek` (클라이언트는 `VORTEK_SERVER_PATH` 환경 변수).
- MIT-SHM · GLX 확장은 알리지 않는다 (SysV 공유 메모리는 앱에서 막힐 수 있고, GLX 렌더러는 싣지 않는다).
- `GLRenderer.setContentRegion`: X 화면 왼쪽 위의 플러그인 창 자리만 보여 준다. `readFrame`: 시험용 화면 읽기.
- 화면(GL)이 아직 없을 때도 자원 정리가 되게 (`XServer.runOnRenderThread`).
- Winlator 액티비티 · 설정 창 · androidx 대신 작은 대역 (`XServerDisplayActivity`, `contentdialog`, `androidx/...`).
- 새 NDK 에서 빠진 헤더 포함 (`time.h`, `string.h`), 쓰지 않는 `wine_registry_editor.c` 는 뺐다.

앱 쪽 연결: `android/java/com/pocketdaw/app/WinScreen.java`, `src/bridge/WinScreen.{h,cpp}`, `src/bridge/RemoteEditor.h`.
