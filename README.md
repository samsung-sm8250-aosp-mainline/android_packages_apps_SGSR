# SGSR

Chooses the apps, or the whole system, that are drawn at a lower resolution
and enlarged with SGSR 1, the Snapdragon Game Super Resolution of Qualcomm.

The app stores the choices. The scaling is done by the framework:

- `frameworks/base`: `com.android.server.wm.UpscaleController` scales the
  windows and sets the SGSR 1 shader on them.
- `frameworks/native`: SurfaceFlinger applies the shader of a window to the
  surfaces that the app creates in it.

Nothing is loaded into the apps.

On devices with a CPU scheduler for games, such as LAVD, the app also chooses
when it runs: never, while a game is open, or always. Any app can be taken for
a game. `com.android.server.app.GameSchedulerController` in `frameworks/base`
does the work.

## Frame generation

For the chosen apps, `FrameGenService` draws frames between those of the app, up
to the refresh rate of the screen. `com.android.server.app.FrameGenerationController`
in `frameworks/base` binds it while such an app is on top.

- A virtual display copies the screen into a texture, at 75% of the resolution.
- `jni/framegen.cpp` finds out how each part of the picture moved between two
  frames, and draws the picture at the times in between. It only needs OpenGL
  ES 3.1.
- `jni/session.cpp` gives each frame a refresh of the display. The output is
  turned for the panel, so that the display hardware shows it without a pass of
  SurfaceFlinger on the GPU.
- The result is a layer over the whole screen. It is not in screenshots or
  recordings, and the touches go to the app.

The app is limited to 60, 40 or 30 fps, whichever it can hold. Without the
limit it takes all of the GPU, and its frames come at irregular times.

The newest frame of the app has to wait for the ones before it, so the app
responds later: by two refreshes, and by the time between two frames of the app
less one refresh. Windows that forbid screenshots are black.

## Settings

| Global setting | Value | Read |
| --- | --- | --- |
| `upscale_apps` | `package=scale:sharpness,...` | on every change |
| `upscale_all_apps` | `scale:sharpness;excluded package,...` | at boot |
| `game_scheduler` | `0` off, `1` only in games, `2` always | on every change |
| `game_scheduler_apps` | `package=1,package=0,...` | on every change |
| `frame_generation_apps` | `package,...` | on every change |

The scale and the sharpness are percentages. A scale of 100 keeps the full resolution.

## Adding it to a ROM

Add `SGSR` to `PRODUCT_PACKAGES`. The suggested quality for each
SoC is in `res/values/soc_profiles.xml`.

To offer the scheduler, the device tree needs:

- a service that starts when the property `sys.game_scheduler` is `1`, and stops
  when it is `0`
- the feature `org.vanadium.game_scheduler` in a file in `etc/permissions`
