// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

// Adapted from LHolo backport/26.60. Keep focus for the mirror URL editor.
package verspan.ui;

import android.app.Activity;
import android.graphics.PixelFormat;
import android.os.Build;
import android.view.Gravity;
import android.view.WindowManager;

/** Geometry policy for the menu's application sub-window only.
 *
 * MATCH_PARENT alone can still fit a panel inside a cutout-restricted parent
 * frame. Ask WindowManager to lay out this panel across the current display
 * area, including short-edge cutouts. WindowManager retains responsibility for
 * rotation and multi-window bounds; no physical display size or device offset
 * is substituted for the actual view dimensions consumed by native rendering.
 */
final class VerSpanMenuWindowPolicy {
    private VerSpanMenuWindowPolicy() {}

    static WindowManager.LayoutParams create(Activity activity) {
        WindowManager.LayoutParams params = new WindowManager.LayoutParams();
        params.type = WindowManager.LayoutParams.TYPE_APPLICATION_PANEL;
        params.format = PixelFormat.TRANSLUCENT;
        params.flags = WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN
                | WindowManager.LayoutParams.FLAG_FULLSCREEN;
        params.token = activity.getWindow().getDecorView().getWindowToken();
        params.softInputMode = WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE;
        applyBounds(params);
        return params;
    }

    static void applyBounds(WindowManager.LayoutParams params) {
        params.width = WindowManager.LayoutParams.MATCH_PARENT;
        params.height = WindowManager.LayoutParams.MATCH_PARENT;
        params.gravity = Gravity.CENTER;
        params.x = 0;
        params.y = 0;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            params.layoutInDisplayCutoutMode =
                    WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        }
    }
}
