# clot-win

A tiny Windows screen recorder that zooms in when you click. The first x64 build is **114,176 bytes**.

[Download for Windows x64](https://github.com/vertopolkaLF/clot-win/releases/latest/download/clot-win-x64.zip) · [Watch the 1080p60 demo](https://github.com/vertopolkaLF/clot-win/releases/download/v0.1.0/sunset.mp4) · [Releases](https://github.com/vertopolkaLF/clot-win/releases)

![A click on the sun zooms into a sunset over a mountain lake, then the camera eases back out.](docs/sunset.gif)

Independent Windows experiment inspired by [Clot for macOS](https://github.com/isthisben/clot). Written in Blood and C using Win32 GDI and Windows Media Foundation.

## Try it

Extract the ZIP and open PowerShell in the extracted folder. Run the built-in demo to test the encoder without capturing your desktop or moving your pointer.

~~~powershell
.\rec.exe demo sunset.mp4
~~~

To record **everything visible on your primary monitor**, including notifications, run the following command. Recording starts immediately and ends after 15 seconds. Press **Ctrl+C** to save early.

~~~powershell
.\rec.exe screen recording.mp4 15 60
~~~

- Use a new filename ending in `.mp4`. Existing files are never overwritten.
- Duration is optional and defaults to 5 seconds. The range is 1 to 300 seconds.
- Choose 30 or 60 fps. The default is 60.
- Left clicks draw a ring and trigger a smooth 1.65x zoom. Very short clicks can fall between frames.

## What to expect

The output is a silent H.264 MP4. The recorder fits the primary monitor within 1920 by 1080 while preserving its aspect ratio. It skips ticks under load to keep playback in real time. Media Foundation may choose a software encoder.

The demo above uses a generated landscape and scripted click. The five-second MP4 contains 300 decoded frames at 1920 by 1080. Actual desktop capture adds work and can run slower.

The executable needs Windows x64, Media Foundation and the Visual C++ x64 runtime (`VCRUNTIME140.dll`).

## Build and test

From the repository root, with Blood (tested with 0.0.22) and the Windows SDK installed, run

~~~powershell
New-Item -ItemType Directory -Force dist | Out-Null
blood check
blood lint
blood build --release --opt z -o dist\rec.exe
python verify.py
~~~

The integration checks require Python, FFmpeg and ffprobe on PATH. They decode synthetic clips at both frame rates, check the zoom and return, and exercise invalid input and overwrite protection. Recording itself uses Windows APIs.

## License

clot-win is released under the [MIT License](LICENSE). The Windows ZIP also includes the [Blood runtime license](licenses/Blood-MIT.txt).
