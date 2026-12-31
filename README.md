# clot-win

[![BloodPkg](https://bloodpkg.org/badge/vertopolkalf/clot-win.svg)](https://bloodpkg.org/pkg/vertopolkalf/clot-win/)

**WRITTEN IN BLOOD.**

Record a window, a screen or a rectangle to MP4 from the Windows command line. The x64 executable is under 200 KiB.

[Download for Windows x64](https://github.com/vertopolkaLF/clot-win/releases/latest/download/clot-win-x64.zip) · [Watch the 1080p60 demo](https://github.com/vertopolkaLF/clot-win/releases/download/v0.2.0/sunset.mp4) · [Releases](https://github.com/vertopolkaLF/clot-win/releases)

![A click on the sun moves it smoothly toward the center as the camera zooms in, then returns to the original view.](docs/sunset.gif)

The preview uses `clot demo --zoom --highlight-clicks`. The landscape and click are generated in memory. The recorder renders the effects directly into the video. **By default you get the original framing, a cursor and no audio.** Zoom and click highlights are independent options.

## Record your first clip

Extract the ZIP, open PowerShell in the extracted folder and run

~~~powershell
.\clot.exe doctor
.\clot.exe record
~~~

Enter a window ID from the list. Press **Ctrl+C** to finish. The MP4 is saved to the current directory with a timestamped filename. To test without recording any windows, run `.\clot.exe demo --out sunset.mp4`.

## Examples

~~~powershell
# List visible windows and use an ID from the first column
.\clot.exe windows
.\clot.exe record --window 612 --duration 12 --out walkthrough.mp4

# Record the whole primary display with system audio and microphone
.\clot.exe record --display --audio both --out desktop.mp4

# Record a rectangle with click highlights and no zoom
.\clot.exe record --region 100,200,1280,720 --highlight-clicks --fps 30 --out tutorial.mp4

# Try each effect on its own
.\clot.exe demo --zoom --out zoom.mp4
.\clot.exe demo --highlight-clicks --out clicks.mp4
~~~

Use a new filename each time. The recorder refuses to overwrite files.

| Option | Behavior |
| --- | --- |
| `--window ID_OR_TITLE` | Capture one window by decimal HWND or exact title, ignoring case. Use an ID if several titles match. |
| `--display` | Record everything visible on the primary monitor, including notifications. |
| `--region X,Y,W,H` | Record visible desktop pixels. Negative coordinates work on secondary monitors. |
| `--out PATH` | New file ending in `.mp4` in an existing directory. |
| `--duration 7.5` | Stop after a positive number of seconds, rounded to a frame. Maximum 24 hours for timed runs. Omit for manual stop. Demo defaults to 5 seconds. |
| `--fps 30` | 1 to 60 frames per second, default 60. This is the target rate. Idle D3D11 sources can use fewer frames. |
| `--res 1080p` or `--res 4k` | Fit inside 1920 by 1080 or 3840 by 2160, preserving aspect ratio without upscaling. |
| `--codec h264` or `--codec hevc` | H.264 is the default. HEVC needs an available encoder. Windows may use software encoding. |
| `--zoom` | Ease directly toward a left click, hold at 1.65x and ease back. The crop stays within the source. |
| `--highlight-clicks` | Draw a fading ring on left clicks. |
| `--no-pointer` | Hide the cursor. Explicitly requested effects still work. |
| `--audio none\|system\|mic\|both` | Choose audio sources. A bare `--audio` selects system audio. `--mic` adds a microphone. |
| `--json` | Emit a JSON result on stdout. Also works with `windows` and `doctor`. |
| `--live-audio` | With `--control`, switch audio sources while recording using the same input pipe. |
| `--control` | Let a parent application pause, resume and stop the recording through a pipe. |

### GPU capture

Clot tries Direct3D 11 for windows and exact full-monitor rectangles. Windows Graphics Capture supplies BGRA textures. A D3D11 video processor scales them and converts to BT.709 NV12 for Media Foundation. No full frame is mapped into CPU memory by this path. The encoder selected by Windows depends on the driver and codec.

When Windows supplies no new image, Clot extends the previous frame and emits a refresh about twice per second. Audio and recording time continue at their original rates. Apps that continually repaint identical content still generate frames.

Zoom, click highlighting, partial or spanning rectangles and the synthetic demo use the original CPU path. Clot can also retry that path during GPU initialization. This happens before the recording reports ready. An interrupted window capture never switches to a desktop crop.

### Audio and privacy

System audio includes **all sound on the default playback device**, even for single-window recordings. The microphone uses the default input device. When both are enabled they are mixed at equal gain into one 48 kHz stereo AAC track. Headphones help avoid echo. If a requested device cannot be opened, recording fails with a diagnostic. `doctor` checks device presence without recording.

Window capture needs a supported Windows Graphics Capture session and a D3D11 device. It never falls back to a screen crop. Closing, minimizing or resizing the window can end the take. Protected windows and apps that stop drawing when hidden can produce blank frames. The recorder samples clicks once per frame, so very short clicks can be missed.

## Embed the CLI in another application

Run the executable without a console window. Redirect stdin, stdout and stderr, and pass an explicit source. For example

~~~text
clot.exe record --region 100,200,1280,720 --control --json --out take.mp4
~~~

Keep stdin open. Send single ASCII bytes and flush after each command. Send `p` to pause, `r` to resume and `q` to finalize. Closing the pipe also finishes the file. The recorder reports `ready`, `paused` and `resumed` on stderr alongside diagnostics. Drain both output streams and wait for process exit before using the MP4. Pauses are excluded from playback time.

With `--control --live-audio`, the parent can change sources without restarting the recording. Send a single ASCII digit and flush. `0` mutes both, `1` selects system audio, `2` selects the microphone and `3` enables both. Each digit replaces the previous selection. The initial choice comes from `--audio` and defaults to silence. Muted intervals keep the AAC track in sync. An `audio_failed N` line on stderr identifies unavailable sources using the same bit mask. Clot stops retrying those sources until the parent requests them again. The JSON result reports `"audio":"live"`. Without `--live-audio` the digits have no effect.

Embedded hosts can also capture the two sources separately and select a mix after recording. See [Clot audio and remuxing](engine/README.md) for the C interface.

On success, stdout contains one JSON object with `path`, `bytes`, `width`, `height`, `fps`, `frames`, `duration_ms`, `missed_ticks`, `idle_ticks`, `pipeline`, `audio` and `codec`. The pipeline is `d3d11` or `cpu`. Ticks without a new sample by design count as `idle_ticks`. Only scheduling losses count as `missed_ticks`. Exit code 0 means success, 1 means a capture or file error, and 2 means invalid arguments or source selection. The host owns its UI, shortcuts and any tray controls.

The original positional commands `screen FILE.mp4 [SECONDS] [FPS]` and `demo FILE.mp4 [SECONDS] [FPS]` still work. The compatibility executable `rec.exe` is identical to `clot.exe`.

## Build and test

Blood handles the command line. The C backend uses Windows Graphics Capture, GDI, WASAPI and Media Foundation to capture and encode video and audio.

Use Windows x64, the Windows SDK, the Visual C++ x64 runtime and Blood (tested with 0.0.22). Run from the repository root.

~~~powershell
New-Item -ItemType Directory -Force dist | Out-Null
blood check
blood lint
blood build --release --opt z -o dist\clot.exe
python verify.py
~~~

The checks use Python, FFmpeg and ffprobe to decode the synthetic demo, measure camera motion, verify effect defaults and test the control pipe. Recording itself uses Windows APIs.

- `python tests/window.py` uses pywin32 to capture a moving test window positioned outside all monitors without activation.
- `python tests/gpu.py` checks GPU downscaling, decoded colors, idle timing and the compatibility path using an offscreen window. It requires D3D11 video processing.
- `python tests/gpu_audio.py` runs in an x64 Native Tools prompt and checks NV12 video at two frames per second alongside continuous synthetic AAC.
- `python tests/live.py` and `python tests/live.py --gpu` check all three mixes and compare the compressed video byte for byte. Run in an x64 Native Tools prompt.
- `python tests/audio.py` runs in an x64 Native Tools prompt. It mixes synthetic PCM and float packets, encodes AAC and checks timing, silence and channel levels without opening audio devices.

Independent Windows project inspired by [Clot for macOS](https://github.com/isthisben/clot).

## License

clot-win is released under the [MIT License](LICENSE). The Windows ZIP also includes the [Blood runtime license](licenses/Blood-MIT.txt).

## Embedding and syncing Picarina

The CLI wraps the [C engine](engine/README.md). Build tests/session.c with
engine/clot.c using the documented flags and libraries and pass a fresh
temporary MP4 path. This test only records synthetic frames.

Commit changes to `engine/` here first. In a clean Picarina checkout, use the
vendored helper to import a specific Clot tag or commit and verify the result.

    python codecs/vendor/clot/sync.py --update ../clot-win --ref v0.5.0
    python codecs/vendor/clot/sync.py
    python tools/Check.py

The helper uses Git subtree with a squashed history. It checks the imported
tree and local changes without contacting GitHub. A full Git history is
needed for verification. To install in a new host from its repository root,
run these PowerShell commands.

    $split = git -C ../clot-win subtree split --prefix=engine v0.5.0
    git fetch --no-tags ../clot-win $split
    git subtree add --prefix=codecs/vendor/clot --squash FETCH_HEAD

Keep host-specific integration outside the imported directory.
