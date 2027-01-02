// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import android.view.View;
import android.widget.FrameLayout;

final class VerSpanOverlay {
    private VerSpanOverlay() {}

    static void position(FrameLayout root, View card) {
        float density = root.getResources().getDisplayMetrics().density;
        // LHolo MenuCardLayout: device insets, scaled minimum content dimensions.
        float scale = VerSpanStyle.menuDensity(root.getContext());
        int minWidth = Math.round((2 * 16 + 112 + 8 + 240) * scale);
        int minHeight = Math.round((2 * 16 + 52 + 8 + 42) * scale);
        int x = Math.min(Math.round(32 * density), Math.max(0, (root.getWidth() - minWidth) / 2));
        int y = Math.min(Math.round(20 * density), Math.max(0, (root.getHeight() - minHeight) / 2));
        int width = root.getWidth() - 2 * x;
        int height = root.getHeight() - 2 * y;
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) card.getLayoutParams();
        if (lp.width == width && lp.height == height && lp.leftMargin == x && lp.topMargin == y) return;
        lp.width = width;
        lp.height = height;
        lp.leftMargin = x;
        lp.topMargin = y;
        card.setLayoutParams(lp);
    }
}
