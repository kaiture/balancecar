package cn.balancecar.joystick;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.MotionEvent;
import android.view.View;

final class JoystickView extends View {
    interface Listener {
        void changed(float position, boolean released);
    }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final boolean vertical;
    private final Listener listener;
    private int pointer = -1;
    private float position;

    JoystickView(Context context, boolean vertical, Listener listener) {
        super(context);
        this.vertical = vertical;
        this.listener = listener;
        setContentDescription(vertical ? "前进后退摇杆" : "左转右转摇杆");
    }

    private float radius() {
        return Math.min(getWidth(), getHeight()) * 0.44f;
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        float x = getWidth() / 2f;
        float y = getHeight() / 2f;
        float radius = radius();
        float knob = radius * 0.27f;
        float travel = radius - knob - 3;

        paint.setColor(0xff101b29);
        canvas.drawCircle(x, y, radius, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(2);
        paint.setColor(0xff33495b);
        canvas.drawCircle(x, y, radius, paint);
        canvas.drawCircle(x, y, radius * 0.52f, paint);
        float line = radius * 0.77f;
        canvas.drawLine(x - line, y, x + line, y, paint);
        canvas.drawLine(x, y - line, x, y + line, paint);
        paint.setStyle(Paint.Style.FILL);

        float knobX = vertical ? x : x + position * travel;
        float knobY = vertical ? y - position * travel : y;
        paint.setColor(!isEnabled() ? 0xff42576a : pointer >= 0 ? 0xff65e5b8 : 0xffa5cbc0);
        canvas.drawCircle(knobX, knobY, knob, paint);
        paint.setColor(0xff132e2b);
        canvas.drawCircle(knobX, knobY, knob * 0.25f, paint);
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (!isEnabled()) return false;
        int index = event.getActionIndex();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                float dx = event.getX(index) - getWidth() / 2f;
                float dy = event.getY(index) - getHeight() / 2f;
                if (Math.hypot(dx, dy) > radius()) return false;
                pointer = event.getPointerId(index);
                getParent().requestDisallowInterceptTouchEvent(true);
                update(event, index);
                return true;
            case MotionEvent.ACTION_MOVE:
                index = event.findPointerIndex(pointer);
                if (index >= 0) update(event, index);
                return true;
            case MotionEvent.ACTION_POINTER_UP:
            case MotionEvent.ACTION_UP:
                if (event.getPointerId(index) == pointer) release();
                return true;
            case MotionEvent.ACTION_CANCEL:
                release();
                return true;
            default:
                return true;
        }
    }

    void release() {
        pointer = -1;
        position = 0f;
        invalidate();
        listener.changed(0f, true);
    }

    private void update(MotionEvent event, int index) {
        float delta = vertical ? getHeight() / 2f - event.getY(index)
                : event.getX(index) - getWidth() / 2f;
        position = Math.max(-1f, Math.min(1f, delta / Math.max(1f, radius() * 0.73f)));
        invalidate();
        listener.changed(position, false);
    }
}
