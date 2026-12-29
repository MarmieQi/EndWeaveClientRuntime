// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import static verspan.ui.VerSpanText.tr;

import android.app.Activity;
import android.graphics.Typeface;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.function.IntConsumer;

import static android.view.ViewGroup.LayoutParams.*;
import static verspan.ui.VerSpanStyle.*;

final class VerSpanNavigation extends LinearLayout {
    private static String[] pageTitles() {
        return new String[]{tr("nav.local"), tr("nav.download"), tr("nav.settings"), tr("nav.language")};
    }

    private String[] pages = pageTitles();
    private final TextView[] items = new TextView[4];
    private final TextView title;
    private final TextView cross;
    private final TextView version;
    private final Paint divider = new Paint();
    private final TextView brand;
    private final LinearLayout side;
    private final LinearLayout header;
    private final int sidePad;
    private final LinearLayout navList;
    private int sidebarWidth;
    private int selected = -1;
    private boolean downloadBadge;

    VerSpanNavigation(Activity act, int initial, IntConsumer onPage, Runnable close) {
        super(act);
        setOrientation(VERTICAL);
        setBackground(box(C_BG_CARD, C_BORDER_SUBTLE, unit(act, 1), unit(act, 14)));
        setElevation(unit(act, 6));
        setClickable(true);
        sidePad = unit(act, 12);
        int pad = unit(act, 24);
        divider.setColor(C_BORDER_SUBTLE);
        divider.setStrokeWidth(Math.max(1, dp(act, 1)));
        header = new LinearLayout(act);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setPadding(sidePad, 0, 0, 0);
        brand = label(act, tr("app.title"), 16);
        brand.setTypeface(Typeface.DEFAULT_BOLD);
        brand.setSingleLine(true);
        brand.setEllipsize(android.text.TextUtils.TruncateAt.END);
        header.addView(brand, new LayoutParams(0, WRAP_CONTENT));
        title = label(act, "", 17);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setPadding(pad, 0, 0, 0);
        header.addView(title, new LayoutParams(0, WRAP_CONTENT, 1));
        cross = label(act, "×", 22);
        cross.setGravity(Gravity.CENTER);
        cross.setContentDescription(tr("action.close"));
        cross.setBackground(pressBox(0, C_BUTTON, 0, 0, unit(act, 10)));
        cross.setOnClickListener(v -> close.run());
        header.addView(cross, new LayoutParams(unit(act, 64), MATCH_PARENT));
        addView(header, new LayoutParams(MATCH_PARENT, unit(act, 52)));

        LinearLayout main = new LinearLayout(act);
        main.setPadding(sidePad, 0, pad, unit(act, 12));
        addView(main, new LayoutParams(MATCH_PARENT, 0, 1));
        side = new LinearLayout(act);
        side.setOrientation(VERTICAL);
        main.addView(side, new LayoutParams(0, MATCH_PARENT));
        ScrollView scroll = new ScrollView(act);
        navList = new NavigationList(act);
        navList.setOrientation(VERTICAL);
        scroll.addView(navList);
        side.addView(scroll, new LayoutParams(MATCH_PARENT, 0, 1));
        for (int i = 0; i < items.length; i++) {
            final int index = i;
            TextView item = items[i] = label(act, pages[i], 14);
            item.setGravity(Gravity.CENTER_VERTICAL);
            item.setMinHeight(unit(act, 40));
            item.setOnClickListener(v -> {
                if (index == selected) return;
                select(act, index);
                navList.invalidate();
                onPage.accept(index);
            });
            LayoutParams lp = new LayoutParams(MATCH_PARENT, WRAP_CONTENT);
            lp.bottomMargin = unit(act, 4);
            navList.addView(item, lp);
        }
        version = label(act, "", 13);
        version.setTextColor(C_TEXT_SECONDARY);
        version.setPadding(unit(act, 6), unit(act, 6), 0, 0);
        side.addView(version);
        content = new LinearLayout(act);
        content.setOrientation(VERTICAL);
        LayoutParams page = new LayoutParams(0, MATCH_PARENT, 1);
        page.leftMargin = sidePad + pad;
        page.topMargin = unit(act, 18);
        main.addView(content, page);
        select(act, initial);
    }

    final LinearLayout content;

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        int width = MeasureSpec.getSize(widthSpec);
        float scale = menuDensity(getContext());
        sidebarWidth = Math.round(Math.min(width * .34f,
                Math.max(130 * scale, Math.min(width * .20f, 185 * scale))));
        brand.getLayoutParams().width = Math.max(0, sidebarWidth - sidePad);
        side.getLayoutParams().width = Math.max(0, sidebarWidth - 2 * sidePad);
        super.onMeasure(widthSpec, heightSpec);
    }

    @Override protected void dispatchDraw(Canvas canvas) {
        super.dispatchDraw(canvas);
        float x = getPaddingLeft() + sidebarWidth;
        float y = header.getBottom();
        canvas.drawLine(x, 0, x, getHeight(), divider);
        canvas.drawLine(x, y, getWidth(), y, divider);
    }

    void setVersion(String game, int protocol) {
        version.setText("MC " + game + "\n" + tr("app.protocol") + " " + protocol);
    }

    void setDownloadBadge(boolean show) {
        if (downloadBadge == show) return;
        downloadBadge = show;
        navList.invalidate();
    }

    void retranslate() {
        pages = pageTitles();
        brand.setText(tr("app.title"));
        for (int i = 0; i < items.length; ++i) {
            items[i].setText(pages[i]);
        }
        if (selected >= 0 && selected < pages.length) {
            title.setText(pages[selected]);
        }
        cross.setContentDescription(tr("action.close"));
    }

    private static TextView label(Activity act, String text, int size) {
        TextView tv = new TextView(act);
        tv.setText(text);
        tv.setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, menuDensity(act) * size);
        tv.setIncludeFontPadding(false);
        tv.setTextColor(C_TEXT_PRIMARY);
        return tv;
    }

    private void select(Activity act, int page) {
        selected = page;
        title.setText(pages[page]);
        for (int i = 0; i < items.length; ++i) {
            TextView item = items[i];
            item.setSelected(i == page);
            item.setBackground(pressBox(i == page ? C_NAV_SELECTED : 0, C_BUTTON, 0, 0, unit(act, 6)));
            item.setPadding(unit(act, 15), 0, unit(act, 4), 0);
        }
    }

    // Draw in the scrolling column so the strip follows both taps and scrolling.
    private final class NavigationList extends LinearLayout {
        private final Paint strip = new Paint(Paint.ANTI_ALIAS_FLAG);
        private final Paint dotPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private float y = -1, height;
        private long previousFrame;

        NavigationList(Activity act) {
            super(act);
            strip.setColor(C_ACCENT);
            dotPaint.setColor(C_UPDATE);
        }

        @Override protected void dispatchDraw(Canvas canvas) {
            super.dispatchDraw(canvas);
            TextView target = items[selected];
            long now = getDrawingTime();
            float dy = target.getTop() - y;
            float dh = target.getHeight() - height;
            if (y < 0 || (Math.abs(dy) <= .5f && Math.abs(dh) <= .5f)) {
                y = target.getTop();
                height = target.getHeight();
                previousFrame = 0;
            } else {
                // LHolo 26.60 MenuView: exponential approach at 18 per second.
                if (previousFrame != 0) {
                    float progress = 1f - (float) Math.exp(-18.0 * (now - previousFrame) / 1000.0);
                    y += dy * progress;
                    height += dh * progress;
                }
                previousFrame = now;
                postInvalidateOnAnimation();
            }
            float scale = menuDensity(getContext());
            float left = 12f * .28f * scale;
            float width = 2.5f * scale;
            float h = Math.round(Math.min(height * .44f, target.getTextSize() * 1.15f));
            float top = y + (height - h) / 2;
            canvas.drawRoundRect(left, top, left + width, top + h, width / 2, width / 2, strip);
            if (downloadBadge && items.length > 1) {
                TextView dl = items[1];
                float r = 3.5f * scale;
                float cx = dl.getRight() - 10f * scale;
                float cy = (dl.getTop() + dl.getBottom()) * 0.5f;
                canvas.drawCircle(cx, cy, r, dotPaint);
            }
        }
    }
}
