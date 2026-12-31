# SGSR

Chooses the apps, or the whole system, that are drawn at a lower resolution
and enlarged with SGSR 1, the Snapdragon Game Super Resolution of Qualcomm.

The app only stores the choices. The work is done by the framework:

- `frameworks/base`: `com.android.server.wm.UpscaleController` scales the
  windows and sets the SGSR 1 shader on them.
- `frameworks/native`: SurfaceFlinger applies the shader of a window to the
  surfaces that the app creates in it.

Nothing is loaded into the apps.

## Settings

| Global setting | Value | Read |
| --- | --- | --- |
| `upscale_apps` | `package=scale:sharpness,...` | on every change |
| `upscale_all_apps` | `scale:sharpness;excluded package,...` | at boot |

Both numbers are percentages. A scale of 100 keeps the full resolution.

## Adding it to a ROM

Add `SGSR` to `PRODUCT_PACKAGES`. The suggested quality for each
SoC is in `res/values/soc_profiles.xml`.
