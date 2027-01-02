/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

package org.vanadium.sgsr;

import android.graphics.PixelFormat;
import android.graphics.SurfaceTexture;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Process;
import android.view.Surface;
import android.view.SurfaceControl;

/**
 * Covers the screen with a copy of it that has generated frames in between.
 *
 * <p>Nothing is loaded into the app below, and its touches are not affected. Without this process
 * the cover is gone.
 */
final class FrameGenSession {
    static {
        System.loadLibrary("sgsr_framegen");
    }

    /** Above everything, as all of the screen is in the copy. */
    private static final int LAYER = 2_000_000_000;

    /**
     * The display enlarges the picture at no cost. With all of the pixels, the GPU would need more
     * than half as much time again, which the app lacks then.
     */
    private static final float SCALE = 0.75f;

    interface IntervalCallback {
        /** Gets the time between the frames of the app, or 0 if there were only a few. */
        void onInterval(long nanos);
    }

    private final HandlerThread mThread;
    private final Handler mHandler;
    private final SurfaceTexture mInput;
    private final Surface mInputSurface;
    private final SurfaceControl mCover;
    private final Surface mCoverSurface;
    private final VirtualDisplay mMirror;
    // Only used on the thread.
    private long mNative;

    FrameGenSession(int screenWidth, int screenHeight, int rotation, float refreshRate)
            throws ReflectiveOperationException {
        int width = Math.round(screenWidth * SCALE / 2) * 2;
        int height = Math.round(screenHeight * SCALE / 2) * 2;
        mCover = new SurfaceControl.Builder().setName("FrameGen").setBufferSize(width, height)
                .setFormat(PixelFormat.RGBX_8888).setOpaque(true).build();
        try (SurfaceControl.Transaction t = new SurfaceControl.Transaction()) {
            // These are not in the public SDK.
            Class<?> type = SurfaceControl.Transaction.class;
            type.getMethod("setLayerStack", SurfaceControl.class, int.class).invoke(t, mCover, 0);
            // Or the copy would show itself.
            type.getMethod("setSkipScreenshot", SurfaceControl.class, boolean.class)
                    .invoke(t, mCover, true);
            // Or the touches for what is below would be dropped.
            type.getMethod("setTrustedOverlay", SurfaceControl.class, boolean.class)
                    .invoke(t, mCover, true);
            t.setLayer(mCover, LAYER)
                    .setScale(mCover, (float) screenWidth / width, (float) screenHeight / height)
                    .setFrameRate(mCover, refreshRate,
                            Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE)
                    .setVisibility(mCover, true)
                    .apply();
        }
        mCoverSurface = new Surface(mCover);

        mInput = new SurfaceTexture(false /* singleBufferMode */);
        mInput.setDefaultBufferSize(width, height);
        mInputSurface = new Surface(mInput);
        mThread = new HandlerThread("FrameGenInput", Process.THREAD_PRIORITY_DISPLAY);
        mThread.start();
        mHandler = new Handler(mThread.getLooper());
        mHandler.post(() -> mNative =
                nativeStart(mInput, mCoverSurface, width, height, rotation, refreshRate));
        mInput.setOnFrameAvailableListener(input -> {
            if (mNative != 0) {
                nativeFrameAvailable(mNative);
            }
        }, mHandler);

        // Also not in the public SDK.
        mMirror = (VirtualDisplay) DisplayManager.class.getMethod("createVirtualDisplay",
                        String.class, int.class, int.class, int.class, Surface.class)
                .invoke(null, "FrameGen", width, height, 0 /* displayIdToMirror */, mInputSurface);
    }

    /** The callback runs on the thread of the session. */
    void takeInterval(IntervalCallback callback) {
        mHandler.post(() -> {
            if (mNative != 0) {
                callback.onInterval(nativeTakeInterval(mNative));
            }
        });
    }

    void stop() {
        // First, so that the screen is not left with an old frame.
        try (SurfaceControl.Transaction t = new SurfaceControl.Transaction()) {
            t.reparent(mCover, null).apply();
        }
        if (mMirror != null) {
            mMirror.release();
        }
        mHandler.post(() -> {
            if (mNative != 0) {
                nativeStop(mNative);
                mNative = 0;
            }
            mInputSurface.release();
            mInput.release();
            mCoverSurface.release();
            mCover.release();
            mThread.quit();
        });
    }

    private static native long nativeStart(SurfaceTexture input, Surface output, int width,
            int height, int rotation, float refreshRate);

    private static native void nativeFrameAvailable(long session);

    private static native long nativeTakeInterval(long session);

    private static native void nativeStop(long session);
}
