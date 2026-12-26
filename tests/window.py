"""Optional pywin32 test. Only the non-activating offscreen test HWND is recorded."""
import json
from pathlib import Path
import subprocess
import tempfile
import time

import win32api
import win32con as c
import win32gui as gui

exe = Path(__file__).resolve().parents[1] / "dist" / "clot.exe"
x = win32api.GetSystemMetrics(c.SM_XVIRTUALSCREEN) - 2500
hwnd = gui.CreateWindowEx(c.WS_EX_LAYERED | c.WS_EX_TOOLWINDOW | c.WS_EX_NOACTIVATE,
                          "STATIC", "clot test", c.WS_POPUP | c.SS_WHITERECT,
                          x, 0, 640, 360, 0, 0, 0, None)
try:
    if gui.GetWindowRect(hwnd)[2] >= win32api.GetSystemMetrics(c.SM_XVIRTUALSCREEN):
        raise RuntimeError("Offscreen placement failed")
    gui.SetLayeredWindowAttributes(hwnd, 0, 255, c.LWA_ALPHA)
    gui.ShowWindow(hwnd, c.SW_SHOWNOACTIVATE)
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "window.mp4"
        with subprocess.Popen([exe, "record", "--window", str(hwnd), "--duration", "2",
                               "--out", out, "--json", "--control"],
                              stdout=subprocess.PIPE, stdin=subprocess.PIPE,
                              stderr=subprocess.PIPE) as p:
            for i in range(400):
                gui.PumpWaitingMessages()
                dc = gui.GetDC(hwnd)
                gui.FillRect(dc, (0, 0, 640, 360), gui.GetStockObject(c.WHITE_BRUSH))
                gui.FillRect(dc, (i % 300, 50, i % 300 + 100, 150), gui.GetStockObject(c.BLACK_BRUSH))
                gui.ReleaseDC(hwnd, dc)
                if p.poll() is not None:
                    break
                if i in (35, 55):
                    p.stdin.write(b"p" if i == 35 else b"r")
                    p.stdin.flush()
                time.sleep(.025)
            out_json, log = p.communicate(timeout=12)
            assert p.returncode == 0, log
            assert b"paused" in log and b"resumed" in log, log
            result = json.loads(out_json)
            print(result)
            assert result["duration_ms"] == 2000
            raw = subprocess.check_output(["ffmpeg", "-v", "error", "-i", out, "-vf",
                                           "scale=64:36,format=gray", "-f", "rawvideo", "-"])
            assert 220 < sum(raw)/len(raw) < 250
            assert min(raw) < 10
            starts = [raw[i:i+64].find(b"\x00") for i in range(64*10, len(raw), 64*36)]
            assert len(set(starts)) >= 4
finally:
    gui.DestroyWindow(hwnd)
