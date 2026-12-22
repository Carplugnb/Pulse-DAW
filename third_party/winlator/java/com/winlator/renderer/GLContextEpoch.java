package com.winlator.renderer;

/**
 * Pulse: GL 컨텍스트 번호.
 *
 * 플러그인 화면을 닫았다 다시 열면 GLSurfaceView 가 떨어졌다 다시 붙고, 그때 GL 컨텍스트가 새로 생긴다.
 * 예전 컨텍스트의 텍스처 · 셰이더 · 버퍼 번호는 새 컨텍스트에서는 없는 것(또는 다른 것)이라, 그대로 쓰면
 * 두 번째부터 화면이 까맣다. 만들 때 이 번호를 적어 두고, 지금 번호와 다르면 없는 것으로 보고 새로 만든다.
 */
public final class GLContextEpoch {
    private static volatile int current = 1;

    private GLContextEpoch() {}

    public static int current() {
        return current;
    }

    public static synchronized void next() {
        current++;
    }
}
