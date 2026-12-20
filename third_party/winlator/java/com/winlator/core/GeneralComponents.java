package com.winlator.core;

import android.content.Context;

/** Pulse: 따로 받은 Vulkan 드라이버(adrenotools)는 쓰지 않는다: 기기 드라이버 그대로 (Adreno · Mali · Xclipse 공통). */
public final class GeneralComponents {
    public enum Type { ADRENOTOOLS_DRIVER }
    public static String getDefinitivePath(Type type, Context context, String name) {
        return null;
    }
}
