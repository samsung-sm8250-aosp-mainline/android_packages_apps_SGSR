/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.app.Service;
import android.content.Intent;
import android.graphics.Point;
import android.hardware.display.DisplayManager;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.Message;
import android.os.Messenger;
import android.os.RemoteException;
import android.util.Log;
import android.view.Display;

/**
 * Generates frames for as long as it is bound.
 *
 * <p>com.android.server.app.FrameGenerationController binds it while an app that the user chose
 * is on top. It sends a message with a messenger for the answers, which are the frame rates that
 * the app has to be limited to.
 *
 * <p>The limit matters: without it the app takes all of the GPU, and its frames come at irregular
 * times, which looks worse than fewer of them.
 */
public final class FrameGenService extends Service implements DisplayManager.DisplayListener {
    private static final String TAG = "FrameGen";

    /** A rotation comes as several changes. */
    private static final long SETTLE_DELAY_MILLIS = 300;

    /** All of them divide 120 Hz evenly. The app gets the first one that it can hold. */
    private static final int[] LIMITS = {60, 40, 30};
    private static final long CHECK_INTERVAL_MILLIS = 1000;
    /** Short drops, as when something loads, do not count. */
    private static final int MOST_SLOW_CHECKS = 3;
    private static final float TOLERANCE = 1.1f;

    private final Handler mHandler = new Handler(Looper.getMainLooper(), this::onMessage);
    private final Runnable mCheck = this::check;
    private final Runnable mStart = this::start;

    private DisplayManager mDisplayManager;
    private FrameGenSession mSession;
    private Point mSize;
    private int mRotation;
    private Messenger mController;
    private int mLimit;
    private int mSlowChecks;

    @Override
    public IBinder onBind(Intent intent) {
        mDisplayManager = getSystemService(DisplayManager.class);
        mDisplayManager.registerDisplayListener(this, mHandler);
        start();
        mHandler.postDelayed(mCheck, CHECK_INTERVAL_MILLIS);
        return new Messenger(mHandler).getBinder();
    }

    @Override
    public void onDestroy() {
        if (mDisplayManager != null) {
            mDisplayManager.unregisterDisplayListener(this);
        }
        mHandler.removeCallbacks(mStart);
        mHandler.removeCallbacks(mCheck);
        stop();
        super.onDestroy();
    }

    private boolean onMessage(Message message) {
        mController = message.replyTo;
        sendLimit();
        return true;
    }

    private void sendLimit() {
        if (mController == null) {
            return;
        }
        try {
            mController.send(Message.obtain(null, 0 /* what */, LIMITS[mLimit], 0));
        } catch (RemoteException e) {
            Log.w(TAG, "The controller is gone", e);
        }
    }

    private void check() {
        mHandler.postDelayed(mCheck, CHECK_INTERVAL_MILLIS);
        if (mSession != null) {
            mSession.takeInterval(nanos -> mHandler.post(() -> onInterval(nanos)));
        }
    }

    private void onInterval(long nanos) {
        if (nanos == 0) {
            return;
        }
        boolean slow = nanos > 1e9f / LIMITS[mLimit] * TOLERANCE;
        mSlowChecks = slow ? mSlowChecks + 1 : 0;
        if (mSlowChecks >= MOST_SLOW_CHECKS && mLimit < LIMITS.length - 1) {
            mLimit++;
            mSlowChecks = 0;
            Log.i(TAG, "The app is too slow, limiting it to " + LIMITS[mLimit] + " fps");
            sendLimit();
        }
    }

    private Point getSize() {
        Point size = new Point();
        mDisplayManager.getDisplay(Display.DEFAULT_DISPLAY).getRealSize(size);
        return size;
    }

    private int getRotation() {
        return mDisplayManager.getDisplay(Display.DEFAULT_DISPLAY).getRotation();
    }

    private void start() {
        stop();
        mSize = getSize();
        mRotation = getRotation();
        float refreshRate = 0;
        for (Display.Mode mode : mDisplayManager.getDisplay(Display.DEFAULT_DISPLAY)
                .getSupportedModes()) {
            refreshRate = Math.max(refreshRate, mode.getRefreshRate());
        }
        try {
            mSession = new FrameGenSession(mSize.x, mSize.y, mRotation, refreshRate);
        } catch (ReflectiveOperationException | RuntimeException e) {
            Log.e(TAG, "Could not start", e);
        }
    }

    private void stop() {
        if (mSession != null) {
            mSession.stop();
            mSession = null;
        }
    }

    @Override
    public void onDisplayAdded(int displayId) {}

    @Override
    public void onDisplayRemoved(int displayId) {}

    @Override
    public void onDisplayChanged(int displayId) {
        if (displayId == Display.DEFAULT_DISPLAY
                && (!getSize().equals(mSize) || getRotation() != mRotation)) {
            stop();
            mHandler.removeCallbacks(mStart);
            mHandler.postDelayed(mStart, SETTLE_DELAY_MILLIS);
        }
    }
}
