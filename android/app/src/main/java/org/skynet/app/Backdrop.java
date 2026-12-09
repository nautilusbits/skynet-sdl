package org.skynet.app;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import android.view.View;
import net.skynetport.skynet.R;

/**
 * The setup screen's backdrop over the game's surface while SetupUi's dialogs
 * show: a dark gunmetal field with faint red scan lines, the app icon in a
 * red glow and the name on the left. The project's own art only, no game
 * files. Port of the C# app's Backdrop.
 */
final class Backdrop extends View {
    /** The scan lines' spacing (dp) and alpha (0-255). */
    private static final float LINE_STEP = 4f;
    private static final int LINE_ALPHA = 22;
    /** The icon's centre (fractions of the view) and side (of the height). */
    private static final float ICON_X = 0.19f;
    private static final float ICON_Y = 0.42f;
    private static final float ICON_SIDE = 0.38f;
    /** The name's size (of the height) and spacing (ems). */
    private static final float NAME_SIZE = 0.08f;
    private static final float NAME_SPACING = 0.3f;
    /** The name's baseline below the icon, in its sizes. */
    private static final float NAME_GAP = 1.4f;
    private static final String NAME = "SKYNET";
    /** The glow around the icon, its radius of the height. */
    private static final float GLOW_RADIUS = 0.55f;
    private static final int MIN_ICON = 192;

    private static final int FIELD_TOP = Color.parseColor("#22252B");
    private static final int FIELD_BOTTOM = Color.parseColor("#08090B");
    private static final int GLOW = Color.parseColor("#55E0281E");
    private static final int RED = Color.parseColor("#FF3B2E");

    private final Paint field = new Paint();
    private final Paint glow = new Paint();
    private final Paint line = new Paint();
    private final Paint iconPaint = new Paint(Paint.FILTER_BITMAP_FLAG | Paint.ANTI_ALIAS_FLAG);
    private final Paint name = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Bitmap icon;

    Backdrop(Context context) {
        super(context);
        icon = icon(context);
        name.setColor(RED);
        name.setTextAlign(Paint.Align.CENTER);
        name.setFakeBoldText(true);
        name.setLetterSpacing(NAME_SPACING);
        line.setColor(RED);
        line.setAlpha(LINE_ALPHA);
    }

    // The launcher icon as a bitmap: an adaptive icon (XML) is painted into one.
    private static Bitmap icon(Context context) {
        Drawable drawable = context.getResources().getDrawable(R.mipmap.ic_launcher, context.getTheme());
        if (drawable == null) {
            return null;
        }
        int side = Math.max(drawable.getIntrinsicWidth(), MIN_ICON);
        Bitmap bitmap = Bitmap.createBitmap(side, side, Bitmap.Config.ARGB_8888);
        drawable.setBounds(0, 0, side, side);
        drawable.draw(new Canvas(bitmap));
        return bitmap;
    }

    // The gradients follow the size.
    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        field.setShader(new LinearGradient(0, 0, 0, h, FIELD_TOP, FIELD_BOTTOM, Shader.TileMode.CLAMP));
        glow.setShader(new RadialGradient(w * ICON_X, h * ICON_Y, h * GLOW_RADIUS, GLOW, Color.TRANSPARENT,
            Shader.TileMode.CLAMP));
        name.setTextSize(h * NAME_SIZE);
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = getWidth();
        float h = getHeight();
        canvas.drawRect(0, 0, w, h, field);
        canvas.drawRect(0, 0, w, h, glow);

        // Scan lines, as on a machine's display.
        float step = LINE_STEP * getResources().getDisplayMetrics().density;
        for (float y = 0; y < h; y += step) {
            canvas.drawLine(0, y, w, y, line);
        }

        // The icon, the name under it.
        float half = h * ICON_SIDE / 2;
        float cx = w * ICON_X;
        float cy = h * ICON_Y;
        if (icon != null) {
            canvas.drawBitmap(icon, null, new RectF(cx - half, cy - half, cx + half, cy + half), iconPaint);
        }
        canvas.drawText(NAME, cx, cy + half + name.getTextSize() * NAME_GAP, name);
    }
}
