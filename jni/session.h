/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <EGL/egl.h>
#include <android/choreographer.h>
#include <android/native_window.h>
#include <android/surface_texture.h>

#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>

namespace framegen {

class Interpolator;

// Shows the frames that arrive in a SurfaceTexture on a window, with generated
// ones for the refreshes of the display in between.
class Session {
  public:
    // Takes over both references.
    // The rotation is the one of the display, in quarters of a circle.
    Session(ASurfaceTexture* input, ANativeWindow* output, int width, int height, int rotation,
            float refresh_rate);
    ~Session();

    void onFrameAvailable();

    // The mean time between the frames of the app since the last call, in
    // nanoseconds, or 0 if the picture hardly moved.
    int64_t takeInterval();

  private:
    struct Grid;

    static void onVsync(const AChoreographerFrameCallbackData* data, void* self);
    void followVsync();
    bool setUpEgl();
    void tearDownEgl();
    void run();
    void loop(Interpolator& interpolator);

    ASurfaceTexture* const input_;
    ANativeWindow* const output_;
    const int width_, height_, rotation_;

    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface surface_ = EGL_NO_SURFACE;

    std::mutex mutex_;
    std::condition_variable wake_;
    bool stop_ = false;
    int pending_ = 0;
    int64_t arrived_ = 0;
    int64_t steps_ = 0;
    int step_count_ = 0;
    int64_t phase_ = 0;
    int64_t period_;

    std::thread vsync_thread_, thread_;
};

}  // namespace framegen
