package androidx.core.graphics;

import android.graphics.Color;

public final class ColorUtils {
    public static double calculateLuminance(int color) {
        return Color.luminance(color);
    }
}
