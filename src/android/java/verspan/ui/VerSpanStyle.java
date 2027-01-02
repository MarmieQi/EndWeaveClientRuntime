// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import android.app.Activity;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.TextView;

final class VerSpanStyle {
    private VerSpanStyle() {}

    static final int C_NAV_SELECTED = 0xFF333336;
    static final int C_BUTTON = 0xFF292929;
    static final int C_BG_CARD = 0xFF131313;
    static final int C_BG_SURFACE = 0xFF1D1D1D;
    static final int C_BG_ELEVATED = 0xFF191919;
    static final int C_BG_INPUT = 0xFF1D1D1D;
    static final int C_BORDER = 0xFF3D3D40;
    static final int C_BORDER_SUBTLE = 0xFF2E2E30;
    static final int C_TEXT_PRIMARY = 0xFFF5F5F5;
    static final int C_TEXT_SECONDARY = 0xFF949499;
    static final int C_ACCENT = 0xFF0078D4;
    static final int C_BUTTON_ACTIVE = 0xFF424242;
    static final int C_UPDATE = 0xFF60B8FF;
    static final int C_GREEN = 0xFF47CC73;
    static final int C_GREEN_BG = 0xFF0D2818;
    static final int C_GREEN_BORDER = 0xFF238636;
    static final int C_BLUE_BG = 0xFF0C2D6B;
    static final int C_BLUE_TEXT = 0xFF93C5FD;
    static final int C_AMBER = 0xFFF59E0B;
    static final int C_AMBER_BG = 0xFF2E220D;
    static final int C_AMBER_TEXT = 0xFFFDE68A;
    static final int C_RED = 0xFFEF4444;

    static int dp(Activity act, float v) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, v, act.getResources().getDisplayMetrics()));
    }

    static GradientDrawable box(int fill, int stroke, int strokePx, float radiusPx) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(fill);
        d.setCornerRadius(radiusPx);
        if (strokePx > 0) d.setStroke(strokePx, stroke);
        return d;
    }

    static StateListDrawable pressBox(int fill, int pressedFill, int stroke, int strokePx, float radiusPx) {
        StateListDrawable sld = new StateListDrawable();
        sld.addState(new int[]{android.R.attr.state_pressed}, box(pressedFill, stroke, strokePx, radiusPx));
        sld.addState(new int[]{}, box(fill, stroke, strokePx, radiusPx));
        return sld;
    }

    // LHolo menu metrics at the default UI scale. The floating entry uses device dp.
    static float menuDensity(android.content.Context context) {
        float density = context.getResources().getDisplayMetrics().density;
        return Math.max(0.8f, Math.min(4f, density)) * 0.85f;
    }

    static int unit(Activity act, float value) {
        return Math.round(menuDensity(act) * value);
    }

    static void sizeWidget(Activity act, TextView view, int inset) {
        view.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 14);
        view.setIncludeFontPadding(false);
        view.setSingleLine(true);
        view.setHeight(unit(act, 34));
        view.setPadding(unit(act, inset), 0, unit(act, inset), 0);
    }

    static TextView makeActionButton(Activity act, String label) {
        TextView tv = new TextView(act);
        tv.setText(label);
        tv.setTextColor(C_TEXT_PRIMARY);
        tv.setGravity(Gravity.CENTER);
        tv.setBackground(pressBox(C_BUTTON, C_BUTTON_ACTIVE, 0, 0, unit(act, 6)));
        sizeWidget(act, tv, 14);
        return tv;
    }

    static TextView makeBadge(Activity act, String text, int bg, int border, int fg) {
        TextView b = new TextView(act);
        b.setText(text);
        b.setTextSize(TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 13);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setTextColor(fg);
        b.setPadding(unit(act, 7), unit(act, 2), unit(act, 7), unit(act, 2));
        b.setBackground(box(bg, border, border != 0 ? unit(act, 1) : 0, unit(act, 5)));
        return b;
    }

}
