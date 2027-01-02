// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import android.app.Activity;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.view.Gravity;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;
import java.util.function.IntConsumer;

import static android.view.ViewGroup.LayoutParams.*;
import static verspan.ui.VerSpanStyle.*;
import static verspan.ui.VerSpanText.tr;

// Java port of LHolo backport/26.60 MenuViewWidgets::combo and its pending list.
final class VerSpanLanguagePage {
    private VerSpanLanguagePage() {}

    private static TextView text(Activity act, String value) {
        TextView v = new TextView(act);
        v.setText(value);
        v.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 14);
        v.setIncludeFontPadding(false);
        v.setTextColor(C_TEXT_PRIMARY);
        v.setGravity(Gravity.CENTER_VERTICAL);
        return v;
    }

    static void bind(Activity act, LinearLayout page, VerSpanNavigation card, Consumer<String> select) {
        List<String> keys = VerSpanText.languageKeys();
        String pref = "language." + VerSpanText.preference;
        int selected = keys.indexOf(pref);
        if (selected < 0) selected = Math.max(0, keys.indexOf("language.en_US"));
        List<String> labels = new ArrayList<>(keys.size());
        for (String key : keys) labels.add(tr(key));
        addComboRow(act, page, card, tr("nav.language"), null, labels, selected, true, 0,
                idx -> select.accept(keys.get(idx).substring("language.".length())));
    }

    static View addComboRow(Activity act, LinearLayout page, VerSpanNavigation card, String title, String subtitle,
                            List<String> labels, int selectedIndex, boolean enabled, int topMarginDp,
                            IntConsumer onSelect) {
        final int[] current = { (selectedIndex >= 0 && selectedIndex < labels.size()) ? selectedIndex : 0 };
        LinearLayout row = new LinearLayout(act);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.setMinimumHeight(unit(act, 42));
        row.setPadding(unit(act, 14), unit(act, subtitle != null ? 7 : 0), unit(act, 14), unit(act, subtitle != null ? 7 : 0));
        row.setBackground(box(0xFF151515, 0xFF252525, unit(act, 1), unit(act, 6)));

        if (subtitle != null && !subtitle.isEmpty()) {
            LinearLayout texts = new LinearLayout(act);
            texts.setOrientation(LinearLayout.VERTICAL);
            texts.addView(text(act, title));
            TextView sub = new TextView(act);
            sub.setText(subtitle);
            sub.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * 13);
            sub.setTextColor(C_TEXT_SECONDARY);
            texts.addView(sub);
            row.addView(texts, new LinearLayout.LayoutParams(0, WRAP_CONTENT, 1));
        } else {
            row.addView(text(act, title), new LinearLayout.LayoutParams(0, WRAP_CONTENT, 1));
        }

        FrameLayout field = new FrameLayout(act);
        field.setBackground(pressBox(0xFF252525, C_BUTTON_ACTIVE, 0, 0, unit(act, 6)));
        TextView value = text(act, labels.isEmpty() ? "" : labels.get(current[0]));
        value.setPadding(unit(act, 10), 0, unit(act, 26), 0);
        value.setSingleLine(true);
        int textWidth = (int) Math.ceil(value.getPaint().measureText(value.getText().toString()));
        int fieldWidth = Math.max(unit(act, 72), textWidth + value.getPaddingLeft() + value.getPaddingRight());
        field.addView(value, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        View arrow = new View(act) {
            final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            final Path path = new Path();
            @Override protected void onDraw(Canvas canvas) {
                float x = getWidth() - unit(act, 16), y = getHeight() / 2f, r = 4.2f * menuDensity(act);
                paint.setColor(C_TEXT_SECONDARY);
                path.rewind();
                path.moveTo(x-r, y-r*.5f);
                path.lineTo(x+r, y-r*.5f);
                path.lineTo(x, y+r*.7f);
                path.close();
                canvas.drawPath(path, paint);
            }
        };
        field.addView(arrow, new FrameLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(fieldWidth, unit(act, 34));
        flp.leftMargin = unit(act, 10);
        field.setOnClickListener(v -> {
            if (!row.isEnabled() || labels.isEmpty()) return;
            expand(act, card, field, labels, current[0], idx -> {
                current[0] = idx;
                String chosen = labels.get(idx);
                value.setText(chosen);
                int w = (int) Math.ceil(value.getPaint().measureText(chosen));
                flp.width = Math.max(unit(act, 72), w + value.getPaddingLeft() + value.getPaddingRight());
                field.setLayoutParams(flp);
                onSelect.accept(idx);
            });
        });
        row.addView(field, flp);
        row.setEnabled(enabled);
        row.setAlpha(enabled ? 1.0f : 0.45f);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(MATCH_PARENT, WRAP_CONTENT);
        if (topMarginDp > 0) rlp.topMargin = unit(act, topMarginDp);
        page.addView(row, rlp);
        return row;
    }

    private static void expand(Activity act, VerSpanNavigation card, View field, List<String> labels, int selected,
                               IntConsumer select) {
        FrameLayout root = (FrameLayout) card.getParent();
        FrameLayout overlay = new FrameLayout(act);
        overlay.setTranslationZ(card.getZ() + 1);
        overlay.setOnClickListener(v -> root.removeView(overlay));
        ScrollView popup = new ScrollView(act);
        popup.setBackground(box(C_BG_SURFACE, C_BORDER, unit(act, 1), unit(act, 4)));
        popup.setClipToOutline(true);
        LinearLayout list = new LinearLayout(act);
        list.setOrientation(LinearLayout.VERTICAL);
        popup.addView(list);
        int height = unit(act, 38), width = field.getWidth();
        for (int i = 0; i < labels.size(); ++i) {
            final int idx = i;
            final boolean active = (i == selected);
            String label = labels.get(i);
            TextView option = text(act, label);
            width = Math.max(width, (int)Math.ceil(option.getPaint().measureText(label)) + unit(act, 32));
            option.setPadding(unit(act, 10), 0, unit(act, 10), 0);
            option.setTextColor(active ? C_TEXT_PRIMARY : C_TEXT_SECONDARY);
            option.setBackground(pressBox(active ? C_NAV_SELECTED : 0, C_BUTTON_ACTIVE, 0, 0, 0));
            option.setSelected(active);
            option.setOnClickListener(v -> {
                root.removeView(overlay);
                if (!active) select.accept(idx);
            });
            FrameLayout line = new FrameLayout(act);
            line.addView(option);
            if (active) {
                View stripe = new View(act);
                stripe.setBackgroundColor(C_ACCENT);
                line.addView(stripe, new FrameLayout.LayoutParams(unit(act, 3), MATCH_PARENT));
            }
            list.addView(line, new LinearLayout.LayoutParams(MATCH_PARENT, height));
        }
        android.graphics.Rect rect = new android.graphics.Rect();
        field.getDrawingRect(rect);
        root.offsetDescendantRectToMyCoords(field, rect);
        int gap = unit(act, 8);
        int available = card.getBottom() - gap - rect.bottom;
        int above = rect.top - card.getTop() - gap;
        int full = height * labels.size() + 2 * unit(act, 1);
        boolean up = full > available && above > available;
        int h = Math.min(full, up ? above : available);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                Math.min(width, card.getWidth() - unit(act, 24)), h);
        lp.leftMargin = Math.max(card.getLeft() + gap, rect.right - lp.width);
        lp.topMargin = up ? rect.top - h : rect.bottom;
        overlay.addView(popup, lp);
        root.addView(overlay);
    }
}
