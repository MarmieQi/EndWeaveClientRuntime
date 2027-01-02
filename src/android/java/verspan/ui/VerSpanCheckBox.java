// SPDX-FileCopyrightText: 2026 MarmieQi
// SPDX-License-Identifier: Apache-2.0

package verspan.ui;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.widget.CheckBox;

import static verspan.ui.VerSpanStyle.*;

final class VerSpanCheckBox extends CheckBox {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);

    VerSpanCheckBox(Context context) {
        super(context);
        setButtonDrawable(null);
        setBackground(null);
    }

    @Override protected void onDraw(Canvas canvas) {
        float size = getWidth();
        float density = menuDensity(getContext());
        float radius = 2.6f * density;
        if (!isChecked()) {
            float inset = 0.7f * density;
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(2 * inset);
            paint.setColor(C_BORDER);
            canvas.drawRoundRect(inset, inset, size - inset, size - inset, radius, radius, paint);
            return;
        }
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(C_ACCENT);
        canvas.drawRoundRect(0, 0, size, size, radius, radius, paint);
        paint.setColor(0xFFFFFFFF);
        paint.setStrokeWidth(2 * density);
        paint.setStrokeCap(Paint.Cap.ROUND);
        canvas.drawLine(.216f * size, .52f * size, .42f * size, .808f * size, paint);
        canvas.drawLine(.42f * size, .808f * size, .832f * size, .26f * size, paint);
    }
}
