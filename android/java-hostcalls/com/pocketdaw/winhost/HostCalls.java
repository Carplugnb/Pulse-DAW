package com.pocketdaw.winhost;

import android.os.IBinder;

/**
 * 악기 앱(Pulse)과 Windows 플러그인을 대신 돌리는 앱 사이의 약속. 두 앱이 같은 파일을 넣는다.
 *
 * 두 앱은 서로 다른 프로그램이다: 플러그인 앱은 소스가 열린 앱(GPL · LGPL 부품이 든다)이고, 악기 앱은 묶인 서비스(Binder)로 부탁만 한다.
 * 소리는 함께 비춰 보는 메모리(bridge/Protocol.h 의 SharedBlock)로, 명령은 127.0.0.1 의 소켓으로 오간다. 여기서는 그 준비만 한다.
 */
public final class HostCalls
{
    /** 플러그인 앱. 시험에서는 다른 이름일 수 있어서 이 동작(ACTION)으로 찾는다 */
    public static final String PACKAGE = "com.pocketdaw.winhost";
    public static final String ACTION = "com.pocketdaw.winhost.HOST";
    public static final String DESCRIPTOR = "com.pocketdaw.winhost.Host";
    public static final int VERSION = 1;

    private static final int FIRST = IBinder.FIRST_CALL_TRANSACTION;
    /** → int 약속의 판, int 준비 단계 (0 없음 · 1 준비 중 · 2 준비됨 · 3 허락 안 됨), String 한마디, String 플러그인 목록의 판 */
    public static final int STATUS = FIRST;
    /** → String 플러그인 목록 (JUCE PluginDescription XML) */
    public static final int PLUGINS = FIRST + 1;
    /** int 크기 → ParcelFileDescriptor, String 플러그인 쪽에서 여는 이름 */
    public static final int SHARED = FIRST + 2;
    /** String[] 호스트에 넘길 인수 → int 번호 (0 = 못 띄웠다), String 까닭 */
    public static final int START = FIRST + 3;
    /** int 번호 → int 돌고 있나, int 끝난 코드 */
    public static final int RUNNING = FIRST + 4;
    /** int 번호 */
    public static final int KILL = FIRST + 5;
    /** IBinder 붙일 화면의 표, int 디스플레이, int 너비, int 높이 → SurfaceControlViewHost.SurfacePackage (없으면 null) */
    public static final int SCREEN_OPEN = FIRST + 6;
    /** int 너비, int 높이 */
    public static final int SCREEN_SIZE = FIRST + 7;
    /** String 이름, float[] 값 → float[] 답 (화면의 배율 · 자리 · 도구) */
    public static final int SCREEN_DO = FIRST + 8;
    /** String 주소 목록을 한 번에: 플러그인이 열어 달라고 한 인터넷 주소 → String[] */
    public static final int LINKS = FIRST + 9;
    /** int 기다릴 시간(ms) → byte[] 지금 그려진 플러그인 화면의 PNG (한 번에 1 MB 까지라 긴 쪽을 줄인다). 못 읽으면 null.
        묶어 띄운 화면은 부탁한 앱에서 베낄 수 없어서, 그린 앱이 준다: 까맣기만 한지 알아채는 데 쓴다 */
    public static final int SCREEN_COPY = FIRST + 10;
    /** int 몇째부터 → int 모두 몇 개, String[] "자리\t크기\t바꾼 때(ms)" (한 번에 1000개까지): 이 앱에 있는 곡 · 소리 · 프리셋 · 목소리.
        새 앱으로 옮겨 갈 때 쓴다. 같은 열쇠로 서명한 앱에게만 답한다 */
    public static final int FILES = FIRST + 11;
    /** String FILES 가 알려 준 자리 → ParcelFileDescriptor (읽기만) */
    public static final int FILE = FIRST + 12;

    private HostCalls() {}
}
