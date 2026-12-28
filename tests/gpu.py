"""GPU scaling, color, quiet-frame timing and CPU fallback on a private offscreen HWND."""
import ctypes
import json
from pathlib import Path
import subprocess
import tempfile
import time

import win32api
import win32con as c
import win32gui as gui

exe = Path(__file__).resolve().parents[1] / "dist" / "clot.exe"
ctypes.windll.user32.SetProcessDPIAware()
left = win32api.GetSystemMetrics(c.SM_XVIRTUALSCREEN)
hwnd = gui.CreateWindowEx(c.WS_EX_LAYERED | c.WS_EX_TOOLWINDOW | c.WS_EX_NOACTIVATE,
                          "STATIC", "Clot GPU test", c.WS_POPUP | c.SS_WHITERECT,
                          left - 3200, 0, 2560, 1440, 0, 0, 0, None)


def record(path, *extra):
    cmd = [exe, "record", "--window", str(hwnd), "--duration", "2.25", "--no-pointer",
           "--out", path, "--json", "--control", *extra]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW) as p:
        until = time.monotonic() + 15
        while p.poll() is None and time.monotonic() < until:
            gui.PumpWaitingMessages()
            time.sleep(.005)
        if p.poll() is None:
            p.kill()
            raise RuntimeError("Recording timed out")
        stdout, stderr = p.communicate()
        assert p.returncode == 0, stderr
    result = json.loads(stdout)
    print(result)
    stream, = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-of", "json", path]))["streams"]
    assert (stream["width"], stream["height"]) == (1920, 1080)
    assert abs(float(stream["duration"]) - 2.25) < .025, stream
    assert result["frames"] + result["missed_ticks"] + result["idle_ticks"] == 135
    return result


try:
    if gui.GetWindowRect(hwnd)[2] >= left:
        raise RuntimeError("Offscreen placement failed")
    gui.SetLayeredWindowAttributes(hwnd, 0, 255, c.LWA_ALPHA)
    gui.ShowWindow(hwnd, c.SW_SHOWNOACTIVATE)
    gui.UpdateWindow(hwnd)
    dc = gui.GetDC(hwnd)
    for i, color in enumerate([0x0000ff, 0x00ff00, 0xff0000, 0xffffff]):
        brush = gui.CreateSolidBrush(color)
        gui.FillRect(dc, (640*i, 0, 640*(i+1), 1440), brush)
        gui.DeleteObject(brush)
    gui.ReleaseDC(hwnd, dc)
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / "gpu.mp4"
        data = record(path)
        assert data["pipeline"] == "d3d11" and 4 <= data["frames"] <= 10, data
        pixels = subprocess.check_output([
            "ffmpeg", "-v", "error", "-xerror", "-i", path, "-vf", "scale=64:36,format=rgb24",
            "-fps_mode", "passthrough", "-f", "rawvideo", "-"])
        assert len(pixels) == data["frames"] * 64 * 36 * 3
        for offset in range(0, len(pixels), 64 * 36 * 3):
            for col, expected in enumerate([(255,0,0), (0,255,0), (0,0,255), (255,255,255)]):
                start = offset + (18*64 + col*16 + 8)*3
                actual = pixels[start:start+3]
                assert max(abs(a-b) for a, b in zip(actual, expected)) < 22, (actual, expected)
        assert record(Path(folder) / "cpu.mp4", "--highlight-clicks")["pipeline"] == "cpu"
finally:
    gui.DestroyWindow(hwnd)
