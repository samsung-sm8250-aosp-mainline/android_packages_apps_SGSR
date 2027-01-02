/*
 * SPDX-FileCopyrightText: The LineageOS Project
 * SPDX-License-Identifier: Apache-2.0
 */

#include "session.h"

#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <GLES2/gl2ext.h>
#include <android/choreographer.h>
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <android/looper.h>
#include <pthread.h>
#include <sys/resource.h>
#include <time.h>

#include <algorithm>
#include <cstdlib>

#include "framegen.h"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "FrameGen", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "FrameGen", __VA_ARGS__)

namespace framegen {
namespace {

// SurfaceFlinger needs the frame before the refresh, and the GPU has to draw it
// first. With less, two frames are ready at once and one of them is not shown.
constexpr int kLead = 2;  // refreshes

// A longer pause is not motion, as in a menu.
constexpr int64_t kLongestInterval = 70'000'000;
constexpr int kMostParts = 5;
constexpr int kFewestSteps = 20;
constexpr int64_t kReportInterval = 10'000'000'000;

int64_t now() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1'000'000'000ll + t.tv_nsec;
}

}  // namespace

// Numbers the refreshes of the display.
struct Session::Grid {
    int64_t phase = 0;
    int64_t period = 0;

    int64_t slotAt(int64_t time) const {
        const int64_t d = time - phase;
        return d >= 0 ? (d + period - 1) / period : -(-d / period);
    }
    int64_t timeOf(int64_t slot) const { return phase + slot * period; }
};

Session::Session(ASurfaceTexture* input, ANativeWindow* output, int width, int height,
                 int rotation, float refresh_rate)
    : input_(input),
      output_(output),
      width_(width),
      height_(height),
      rotation_(rotation),
      period_(int64_t(1e9 / refresh_rate)) {
    // The display cannot turn a picture. Hand it over in the orientation of the
    // panel, or SurfaceFlinger has to draw every frame again with the GPU.
    const bool sideways = rotation % 2 != 0;
    ANativeWindow_setBuffersGeometry(output_, sideways ? height : width, sideways ? width : height,
                                     AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM);
    constexpr int32_t kBack[] = {
            ANATIVEWINDOW_TRANSFORM_IDENTITY,
            ANATIVEWINDOW_TRANSFORM_ROTATE_270,
            ANATIVEWINDOW_TRANSFORM_ROTATE_180,
            ANATIVEWINDOW_TRANSFORM_ROTATE_90,
    };
    ANativeWindow_setBuffersTransform(output_, kBack[rotation % 4]);
    vsync_thread_ = std::thread([this] { followVsync(); });
    thread_ = std::thread([this] { run(); });
}

Session::~Session() {
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join();
    vsync_thread_.join();
    ANativeWindow_release(output_);
    ASurfaceTexture_release(input_);
}

void Session::onFrameAvailable() {
    {
        std::lock_guard lock(mutex_);
        pending_++;
        const int64_t time = now();
        if (time - arrived_ < kLongestInterval) {
            steps_ += time - arrived_;
            step_count_++;
        }
        arrived_ = time;
    }
    wake_.notify_all();
}

int64_t Session::takeInterval() {
    std::lock_guard lock(mutex_);
    const int64_t interval = step_count_ < kFewestSteps ? 0 : steps_ / step_count_;
    steps_ = 0;
    step_count_ = 0;
    return interval;
}

void Session::onVsync(const AChoreographerFrameCallbackData* data, void* self) {
    if (AChoreographerFrameCallbackData_getFrameTimelinesLength(data) < 2) return;
    const int64_t first =
            AChoreographerFrameCallbackData_getFrameTimelineExpectedPresentationTimeNanos(data, 0);
    const int64_t second =
            AChoreographerFrameCallbackData_getFrameTimelineExpectedPresentationTimeNanos(data, 1);
    if (second <= first) return;
    auto* session = static_cast<Session*>(self);
    std::lock_guard lock(session->mutex_);
    session->phase_ = first;
    session->period_ = second - first;
}

// The refreshes are regular, so a look at them from time to time is enough.
void Session::followVsync() {
    pthread_setname_np(pthread_self(), "framegen-vsync");
    ALooper_prepare(0);
    AChoreographer* choreographer = AChoreographer_getInstance();
    std::unique_lock lock(mutex_);
    while (!stop_) {
        lock.unlock();
        AChoreographer_postVsyncCallback(choreographer, onVsync, this);
        ALooper_pollOnce(100, nullptr, nullptr, nullptr);
        lock.lock();
        wake_.wait_for(lock, std::chrono::milliseconds(50), [this] { return stop_; });
    }
    lock.unlock();
    // The last callback may still be due, and it refers to this object.
    for (int i = 0; i < 3; i++) ALooper_pollOnce(20, nullptr, nullptr, nullptr);
}

bool Session::setUpEgl() {
    display_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(display_, nullptr, nullptr);
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint config_attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                                        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
                                        EGL_RED_SIZE,        8,
                                        EGL_GREEN_SIZE,      8,
                                        EGL_BLUE_SIZE,       8,
                                        EGL_ALPHA_SIZE,      0,
                                        EGL_NONE};
    EGLConfig config;
    EGLint count = 0;
    eglChooseConfig(display_, config_attributes, &config, 1, &count);
    if (count == 0) return false;
    // Before the game, or the frames come too late.
    const EGLint context_attributes[] = {EGL_CONTEXT_MAJOR_VERSION,
                                         3,
                                         EGL_CONTEXT_MINOR_VERSION,
                                         1,
                                         EGL_CONTEXT_PRIORITY_LEVEL_IMG,
                                         EGL_CONTEXT_PRIORITY_HIGH_IMG,
                                         EGL_NONE};
    context_ = eglCreateContext(display_, config, EGL_NO_CONTEXT, context_attributes);
    surface_ = eglCreateWindowSurface(display_, config, output_, nullptr);
    if (!eglMakeCurrent(display_, surface_, surface_, context_)) return false;
    // With 0, a new frame would replace the one that still waits for its time.
    eglSwapInterval(display_, 1);
    EGLint priority = 0;
    eglQueryContext(display_, context_, EGL_CONTEXT_PRIORITY_LEVEL_IMG, &priority);
    LOGI("Started with %dx%d%s", width_, height_,
         priority == EGL_CONTEXT_PRIORITY_HIGH_IMG ? "" : ", without priority on the GPU");
    return true;
}

void Session::tearDownEgl() {
    eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surface_ != EGL_NO_SURFACE) eglDestroySurface(display_, surface_);
    if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
    eglReleaseThread();
}

void Session::run() {
    pthread_setname_np(pthread_self(), "framegen");
    setpriority(PRIO_PROCESS, 0, -10);
    if (setUpEgl()) {
        Interpolator interpolator;
        if (interpolator.init(width_, height_, true /* external_input */)) {
            interpolator.turn(rotation_);
            loop(interpolator);
        } else {
            LOGE("Could not set up the interpolator");
        }
    } else {
        LOGE("No OpenGL ES 3.1 context: %#x", eglGetError());
    }
    tearDownEgl();
}

void Session::loop(Interpolator& interpolator) {
    const auto present_at = reinterpret_cast<PFNEGLPRESENTATIONTIMEANDROIDPROC>(
            eglGetProcAddress("eglPresentationTimeANDROID"));
    GLuint texture = 0;
    glGenTextures(1, &texture);
    ASurfaceTexture_attachToGLContext(input_, texture);

    Grid grid;
    int64_t last = 0;      // when the last frame came
    int64_t interval = 0;  // between the frames of the game
    int64_t clock = 0;     // when the last frame came, without the jitter
    int64_t shown = 0;     // the last refresh that has a frame
    int64_t report = now();
    int received = 0, generated = 0;

    for (;;) {
        int64_t arrived;
        int pending;
        Grid next;
        {
            std::unique_lock lock(mutex_);
            wake_.wait(lock, [this] { return pending_ > 0 || stop_; });
            if (stop_) break;
            pending = pending_;
            pending_ = 0;
            arrived = arrived_;
            next = {phase_, period_};
        }
        while (pending-- > 0) ASurfaceTexture_updateTexImage(input_);
        float transform[16];
        ASurfaceTexture_getTransformMatrix(input_, transform);

        if (grid.period != 0) {
            // Keeps the number of the last refresh with the new phase.
            shown = next.slotAt(grid.timeOf(shown) - next.period / 2);
        }
        grid = next;

        const int64_t step = arrived - last;
        last = arrived;
        const bool moving = step < kLongestInterval && step > grid.period * 3 / 2;
        if (moving) {
            const bool same = interval != 0 && std::llabs(step - interval) < interval / 2;
            interval = same ? (interval * 7 + step) / 8 : step;
        }
        const int64_t error = arrived - clock - interval;
        clock = moving && clock != 0 && std::llabs(error) < grid.period
                        ? clock + interval + error / 8
                        : arrived;

        interpolator.push(texture, transform);
        received++;

        const auto show = [&](int64_t slot) {
            // Somewhat earlier, as the refresh is not exactly at the time foretold.
            present_at(display_, surface_, grid.timeOf(slot) - grid.period / 3);
            eglSwapBuffers(display_, surface_);
        };

        // Every frame gets a refresh of its own. The one that just came waits for
        // about the time until the next one, and those in between are filled.
        const int64_t soonest = clock + kLead * grid.period;
        const int64_t first = std::max(grid.slotAt(soonest), shown + 1);
        int64_t final = first;
        if (interpolator.ready() && moving) {
            final = std::max(grid.slotAt(soonest + interval) - 1, first);
            const int64_t from = final - shown > kMostParts ? first - 1 : shown;
            if (final > first) interpolator.estimate();
            for (int64_t slot = first; slot < final; slot++) {
                const float t = float(slot - from) / float(final - from);
                interpolator.prepare(t);
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                interpolator.draw(t);
                show(slot);
                generated++;
            }
        }
        shown = final;
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        interpolator.drawLast();
        show(final);

        if (const int64_t elapsed = now() - report; elapsed > kReportInterval) {
            LOGI("%.1f fps from the app, %.1f fps with the generated frames",
                 received * 1e9 / elapsed, (received + generated) * 1e9 / elapsed);
            report += elapsed;
            received = generated = 0;
        }
    }
    ASurfaceTexture_detachFromGLContext(input_);
}

}  // namespace framegen
