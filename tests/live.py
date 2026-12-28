"""Clot live controls and lossless video remux. Run in the x64 Native Tools shell."""
from array import array
import json
from pathlib import Path
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[1]


def read(*args):
    return subprocess.check_output(args, creationflags=subprocess.CREATE_NO_WINDOW, timeout=30)


def video(path):
    return read("ffmpeg", "-v", "error", "-i", path, "-map", "0:v", "-c", "copy", "-f", "h264", "-")


def check(folder, hwnd=None):
    exe = folder / "live.exe"
    path = folder / "silent.mp4"
    libs = "user32 gdi32 ole32 mfplat mfreadwrite mfuuid runtimeobject d3d11 dxguid dwmapi uuid"
    subprocess.run(["cl", "/nologo", "/std:c17", "/O2", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX",
                    "/DUNICODE", "/D_UNICODE", "/DCOBJMACROS", root/"tests/live.c", root/"engine/clot.c",
                    f"/Fe:{exe}", *(f"{lib}.lib" for lib in libs.split())], cwd=folder, check=True)
    read(exe, path, folder/"tracks.pcm", folder, *([str(hwnd)] if hwnd else []))
    original = video(path)
    assert original
    for mask in [1, 2, 3]:
        mixed = folder / f"mix{mask}.mp4"
        assert video(mixed) == original
        v, a = json.loads(read("ffprobe", "-v", "error", "-show_streams", "-of", "json", mixed))["streams"]
        assert abs(float(v["duration"]) - 2) < .025 and abs(float(a["duration"]) - 2) < .025
        pcm = array("h", read("ffmpeg", "-v", "error", "-i", mixed, "-map", "0:a", "-f", "s16le", "-"))
        for channel in (0, 1):
            samples = pcm[24000+channel:72000:2]
            level = sum(map(abs, samples)) / len(samples)
            assert (level > 1500 if mask & (1 << channel) else level < 100), (mask, channel, level)
    print("All three mixes preserved the compressed video, channel selection and duration.")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as work:
        if "--gpu" in sys.argv:
            import win32api
            import win32con as c
            import win32gui as gui
            left = win32api.GetSystemMetrics(c.SM_XVIRTUALSCREEN)
            hwnd = gui.CreateWindowEx(c.WS_EX_NOACTIVATE | c.WS_EX_TOOLWINDOW | c.WS_EX_LAYERED,
                "STATIC", "Clot test", c.WS_POPUP | c.SS_WHITERECT, left-2000, 0, 640, 360, 0, 0, 0, None)
            try:
                assert gui.GetWindowRect(hwnd)[2] < left
                gui.SetLayeredWindowAttributes(hwnd, 0, 255, c.LWA_ALPHA)
                gui.ShowWindow(hwnd, c.SW_SHOWNOACTIVATE)
                gui.UpdateWindow(hwnd)
                check(Path(work), hwnd)
            finally:
                gui.DestroyWindow(hwnd)
        else:
            check(Path(work))
