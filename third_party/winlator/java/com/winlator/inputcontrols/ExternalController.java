package com.winlator.inputcontrols;

import android.view.InputDevice;

/** Pulse: 게임 패드는 X 서버로 보내지 않는다. */
public final class ExternalController {
    public static boolean isGameController(InputDevice device) {
        return false;
    }
}
