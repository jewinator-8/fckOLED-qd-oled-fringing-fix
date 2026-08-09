# fckOLED v0.1

Native Windows utility that corrects QD-OLED text fringing by shifting **only the green
channel vertically by a fractional pixel**.

QD-OLED subpixels are arranged as a triangle, not a stripe. Windows subpixel text rendering
(ClearType) assumes RGB stripe geometry, so glyph edges get a green/magenta fringe. Nudging
the green channel down by a fraction of a pixel cancels most of it.

Default correction: **Green Y = +0.597 px**. Red and blue are passed through bit-exact.
The right value is panel- and taste-dependent, and it also depends on the filtering
domain — with linear-light filtering enabled the number that looks best is typically
noticeably larger. See [Filtering domain](#filtering-domain) before copying a value from
anywhere else.

Three reconstruction filters are available for the green channel: 2-tap **Linear**, 4-tap
**Catmull-Rom** and 8-tap **Lanczos-4**, so higher-quality fractional-delay reconstruction
can be compared against the cheap one. Lanczos-4 is a reconstruction filter, not a
sharpening filter — there is no sharpening in fckOLED.

## What v0.1 does *not* do

No Red X/Y, no Blue X/Y, no Green X, no sharpening, no HDR, no per-monitor profiles, no
settings file. One correction, one monitor, one pass.

## Requirements

- Windows 10 version 2004 (build 19041) or newer, or Windows 11
  (`WDA_EXCLUDEFROMCAPTURE` is required and does not exist before 2004)
- x64
- A GPU with Direct3D 11 feature level 11.0
- The **primary monitor in SDR mode**. If HDR / Advanced Color is enabled on it, the app
  shows an error and exits rather than displaying wrong colors.

## Build

Visual Studio 2022/2026 with the "Desktop development with C++" workload, or from a
Developer prompt:

```
msbuild fckOLED\fckOLED.vcxproj /p:Configuration=Release /p:Platform=x64
```

Output: `fckOLED\x64\Release\fckOLED.exe`. No NuGet, no vcpkg, no third-party code.

Linked libraries (via `#pragma comment(lib, ...)` in `main.cpp`):
`d3d11.lib`, `dxgi.lib`, `d3dcompiler.lib`, `user32.lib`, `gdi32.lib`, `comctl32.lib`,
`shell32.lib`.

## Run

Double-click the exe. A borderless click-through overlay covers the primary monitor and
shows the corrected desktop; input passes straight through it to whatever is underneath.
A single instance is enforced by a named mutex.

There is no window on screen at startup — open the settings from the notification area
icon or with **Ctrl+Alt+F10**. Exit with **Ctrl+Alt+F12**, the tray menu, or the
**Quit** button.

## Notification area icon

fckOLED puts an icon in the notification area. Left-click opens the settings window;
right-click gives Enabled, Settings, Test pattern, Linear-light filtering, Anti-ringing
clamp and Quit. The tooltip shows the current shift, or "waiting for capture" while
capture is unavailable. The icon is drawn at runtime, so the project still ships no
`.ico` or `.rc`, and it is re-added automatically if Explorer restarts.

## Losing and regaining capture

Locking the session, switching user, a UAC secure desktop, a resolution change or a
driver reset all revoke Desktop Duplication. None of these are treated as fatal:

- the overlay is **hidden immediately**, so the real desktop is visible and usable
  rather than sitting frozen behind a stale corrected frame;
- capture is retried twice a second until it comes back, then the overlay returns after
  the first freshly rendered frame.

There is deliberately no error dialog on this path. A message box here is not topmost,
so it would render *underneath* the fullscreen overlay — invisible, while the frozen
overlay covered the screen.

## Settings window

Ordinary Win32 controls, no GPU work of its own:

- **Enabled** checkbox — same state as Ctrl+Alt+F9. Unchecking hides the overlay and stops
  all correction rendering (0 draws, 0 presents).
- **Green Y slider** — -2.000 .. +2.000 px in 0.001 px steps.
- **Exact value** edit box — type a number, press Enter (or leave the field) to apply.
- **Interpolation** — `Linear - 2 tap`, `Catmull-Rom - 4 tap` or `Lanczos-4 - 8 tap`
  (also on Ctrl+Alt+1/2/3; the combo follows the hotkeys). Not persisted to disk.
- **Linear-light filtering** — decode sRGB per tap, filter, re-encode.
- **Anti-ringing clamp** — clamp the filtered green to the two rows bracketing the
  sample position.
- **Test pattern** — opens a window of 1px rules, alternating rows and text in both
  polarities, for judging the correction by eye or with a macro lens.
- **Start with Windows** — off by default. Writes the current executable path to
  `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`; no elevation, no service, no
  scheduled task, and nothing is left behind when it is unchecked. If the executable is
  moved, the stored path is refreshed automatically on the next launch.

The settings window starts **hidden** (Ctrl+Alt+F10 opens it). It is topmost and sits
above the correction overlay, which forces DWM out of Independent Flip into full
composition: measured here, hidden = ~13 % total GPU, visible = ~47 %.
- **Zero** / **Reset 0.597** buttons.
- Status line, refreshed at most once per second.

The **X** button only hides the window; it never quits the corrector.
The settings window is excluded from capture, so it is never fed back into the correction.

## Hotkeys

| Hotkey | Action |
|---|---|
| Ctrl+Alt+Up | GreenShiftY += 0.01 |
| Ctrl+Alt+Down | GreenShiftY -= 0.01 |
| Ctrl+Alt+F8 | reset to the default +0.597 |
| Ctrl+Alt+F9 | toggle correction/overlay on/off |
| Ctrl+Alt+F10 | show/hide the settings window |
| Ctrl+Alt+F12 | exit |
| Ctrl+Alt+1 | filter: Linear |
| Ctrl+Alt+2 | filter: Catmull-Rom |
| Ctrl+Alt+3 | filter: Lanczos-4 |
| Ctrl+Alt+G | toggle linear-light filtering |
| Ctrl+Alt+R | toggle the anti-ringing clamp |
| Ctrl+Alt+T | show/hide the test pattern |
| Ctrl+Alt+0 | test: shift 0.0 (output must be identical to the desktop) |
| Ctrl+Alt+5 | test: shift 0.5 (green = 50/50 of this row and the row above) |
| Ctrl+Alt+Shift+1 | test: shift 1.0 (green moves exactly one pixel down) |

Range is clamped to [-2.0, +2.0]. Hotkeys and the settings controls drive one canonical
state, so changing either updates the other. If another program already owns one of these
hotkeys, a warning is logged at startup instead of failing silently.

Every change is logged with `OutputDebugStringW` (view with DebugView / the VS Output
window). Set the environment variable `FCKOLED_LOG=1` to also append the same lines to
`%TEMP%\fckOLED.log`.

## Sign convention

Positive `GreenShiftY` moves the **displayed** green image **down**. To move content down,
a destination pixel must sample from *above* itself, so destination row `y` reads green
from source rows `y` and `y-1`:

```
green(y) = lerp(src[y].g, src[y-1].g, GreenShiftY)      // GreenShiftY >= 0
green(y) = lerp(src[y].g, src[y+1].g, |GreenShiftY|)    // GreenShiftY <  0
```

Two `Texture2D.Load` calls, no sampler, no filtering unit, clamped at the first/last
scanline. Red and blue come from the center texel untouched.

For `0 < GreenShiftY < 1` the Linear weights are exactly `(1 - shift)` on row `y` and
`shift` on row `y - 1`; at the default 0.597 that is 0.403 / 0.597.

Catmull-Rom reconstructs green at source row `y - GreenShiftY` from four vertical taps
with the standard cubic, then saturates. R and B still come from the center texel.

Lanczos-4 reconstructs green from eight vertical taps using `sinc(x) * sinc(x/4)`.
**All filter math runs on the CPU**: the eight integer offsets and eight normalized
weights are recomputed only when the shift or the mode changes, and uploaded into the same
small constant buffer. The shader contains no sinc, no sin, no transcendentals and no
dynamic indexing — only Loads and multiply-adds. Weights are normalized so DC brightness
is preserved, and the negative lobes are deliberately *not* clamped to the local min/max;
the UNORM render target clamps the final value on write, so no `saturate()` is used.

There are four separate pixel shaders, selected on the CPU — no dynamic branching:

| GreenShiftY | Shader | Loads per pixel |
|---|---|---|
| exactly 0 | zero-shift reference | 1 |
| exactly ±1 | 2-tap with weight 1 (whole-pixel move, exact) | 2 |
| Linear | 2-tap lerp | 2 |
| Catmull-Rom | 4-tap cubic + 1 center load for R/B | 5 |
| Lanczos-4 | 8 taps; tap 0 *is* the center texel, reused for R/B | 8 |

At `GreenShiftY = 0` the shader is literally `return Source.Load(int3(int2(pos.xy), 0));`
— no lerp, no neighbour, no UV, no sampler — so it is the reference for judging sharpness.

## Architecture

```
DXGI Desktop Duplication (GPU texture)
        |
        v
one pixel shader (2 Loads, lerp on .g only)
        |
        v
flip-model swapchain backbuffer
        |
        v
Present
```

| File | Responsibility |
|---|---|
| `main.cpp` | `wWinMain`, single-instance guard, library pragmas |
| `App.h/.cpp` | both windows, hotkeys, message pump, capture-driven loop, recovery, stats, canonical state |
| `SettingsWindow.h/.cpp` | the Win32 settings window and its controls |
| `TrayIcon.h/.cpp` | notification area icon, its menu and its host window |
| `TestPatternWindow.h/.cpp` | GDI test pattern, deliberately not capture-excluded |
| `DxContext.h/.cpp` | primary monitor → owning adapter/output, D3D11 device, swapchain, RTV |
| `DesktopDuplicator.h/.cpp` | `DuplicateOutput1`, `AcquireNextFrame`, `ReleaseFrame` |
| `GreenShiftRenderer.h/.cpp` | shaders, constant buffer, SRV cache, `Draw(3, 0)` |
| `Shaders.h` | the four HLSL sources (compiled once at startup with `D3DCompile`) |

Notes:

- **Click-through**: the overlay is `WS_EX_LAYERED | WS_EX_TRANSPARENT` with
  `SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA)` — fully opaque, but input passes
  straight to the real window underneath. `WS_EX_TRANSPARENT` and `WM_NCHITTEST`
  returning `HTTRANSPARENT` are *not* enough on their own for windows owned by other
  processes: measured on this machine, removing only `WS_EX_LAYERED` made 3 of 4 probe
  points hit the overlay again. No input is ever synthesized or forwarded.

- The primary `HMONITOR` is matched against every adapter's every output, and the D3D11
  device is created on *that* adapter with `D3D_DRIVER_TYPE_UNKNOWN`. Adapter 0 is never
  assumed to own the primary monitor.
- `SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)` is applied before the window is
  ever shown, so the overlay cannot capture itself. Failure is fatal by design.
- The overlay is `WS_POPUP` + `WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
  WS_EX_LAYERED | WS_EX_TRANSPARENT`. It never takes focus, never appears in Alt+Tab or
  the taskbar, and never eats mouse or keyboard input.
- Layering does **not** downgrade presentation: the swap chain is still
  `DXGI_SWAP_EFFECT_FLIP_DISCARD` with the frame-latency waitable object, and `Present`
  returns `S_OK` (verified at runtime, logged at startup).
- The settings window sits in the topmost band above the overlay; the overlay re-asserts
  that order whenever it is shown.
- The overlay is only shown *after* the first corrected frame has been presented, so there
  is no black flash at startup.

## Performance

- The capture drives the loop. `AcquireNextFrame` uses a 50 ms timeout;
  `DXGI_ERROR_WAIT_TIMEOUT` means "nothing changed" → no render, no Present.
- Pointer-only updates (`LastPresentTime == 0`) are skipped: cursor movement costs nothing.
- No CPU pixel processing at all: no GDI, no `BitBlt`, no `Map()`, no staging textures, no
  readback. The desktop image never leaves the GPU.
- Steady state performs zero heap allocations and creates no D3D objects. Shaders, the
  constant buffer, the rasterizer state and the RTV are created once. Shader resource views
  are cached per duplication surface (the pool rotates over a handful of surfaces).
- One fullscreen triangle, one pass, two texel Loads per pixel, no clear (every destination
  pixel is written).
- Idle CPU is ~0.01 s/s; the thread sleeps inside `AcquireNextFrame`. With the correction
  toggled off it blocks in `MsgWaitForMultipleObjectsEx` and does nothing at all — no
  duplication polling, 0 draws, 0 presents, measured 0 % GPU.
- Measured on a 5120x1440 desktop that was updating at 60 fps (GPU Engine counters, sum of
  this process's engines): disabled 0 %, zero-shift 6.4 %, Linear +0.597 6.4 %,
  Catmull-Rom +0.597 6.6 %, Lanczos-4 +0.597 8.3 %. Up to four taps the pass is
  bandwidth-bound and the extra taps are nearly free; eight taps costs about 30 % more
  than Linear. Compositing a fullscreen overlay also costs DWM roughly 16 percentage points on
  top of that, with or without `WS_EX_LAYERED` (25.7 % vs 26.1 % measured).
- Once per second a line is written with `OutputDebugStringW`:
  acquired/s, rendered/s, presented/s, current shift, resolution, duplication format.
  There is no on-screen performance overlay.

## Filtering domain

By default the filter runs directly on the sRGB-encoded values coming out of Desktop
Duplication. That is not the domain in which subpixel light actually recombines, and it
measurably darkens edges: for a 1px black line on white at +0.597, the row below the line
should emit green 0.548 but gamma-space filtering emits 0.261, and total green light
across the feature is short by 8.8 % on black-on-white and 28.1 % on white-on-black. That
asymmetry — a true geometric shift would be polarity-symmetric — is why one polarity can
look better while the other looks fatter and pinker.

**Linear-light filtering** (Ctrl+Alt+G) decodes each tap with the exact sRGB piecewise
transfer, filters, and re-encodes. Whole-pixel shifts skip it: they copy a row verbatim
and a decode/encode round trip could only lose exactness.

Filtering domain also changes what the slider *means*. Measured as the centroid of
emitted green light for a one-pixel impulse:

| slider | gamma-space moves the light by | linear-light + clamp moves it by |
|---|---|---|
| 0.500 | 0.500 px | 0.500 px |
| 0.597 | **0.714 px** | 0.602 px |
| 0.700 | 0.876 px | 0.709 px |
| 0.800 | 0.958 px | 0.810 px |
| 0.900 | 0.991 px | 0.907 px |

In gamma space the scale is badly compressed near the top — everything from about 0.72 to
0.96 px of real displacement is crammed into ~0.15 of slider travel, so that region cannot
be dialled in. In linear light the slider is close to 1:1 and means what it says. Settings
carried over from the old behaviour will therefore need a *larger* number, not the same one.

The negative Lanczos lobes can also clip at black and white, which is a second and
independent source of polarity asymmetry; the **anti-ringing clamp** (Ctrl+Alt+R) bounds
the result to the two rows bracketing the sample position. Both are off by default so the
old behaviour is still the baseline for comparison.

## Known limitations

- Primary monitor only.
- SDR / `B8G8R8A8_UNORM` only; HDR refuses to start.
- Settings are not saved: shift, filter and toggles reset to defaults on every launch.
  "Start with Windows" is the one exception, since it lives in the registry.
- Fullscreen exclusive apps take over the display and the overlay disappears (expected);
  hardware-overlay video planes may also bypass it.
- Changing the shift on a completely static desktop is applied to the next captured frame
  rather than repainted immediately, so on a frozen screen it can wait for the next update.
- Correcting the whole desktop means the overlay is redrawn for any desktop change, so a
  full-screen video costs one extra fullscreen pass per video frame.

## Planned

Green X, Red X/Y, Blue X/Y, per-monitor settings and monitor selection,
saved settings, HDR (scRGB / HDR10) support, dirty and move rectangle
rendering, automatic suspension for fullscreen apps, optional sharpening.
