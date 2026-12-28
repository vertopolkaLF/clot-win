"""Run in a Visual Studio x64 developer shell. No window or sound devices."""
import json
from pathlib import Path
import subprocess
import tempfile


with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "gpu_audio.exe"
    clip = Path(folder) / "quiet.mp4"
    libraries = "user32 gdi32 ole32 mfplat mfreadwrite mfuuid runtimeobject d3d11 dxguid dwmapi uuid"
    subprocess.run(["cl", "/nologo", "/std:c17", "/O2", "/DWIN32_LEAN_AND_MEAN", "/DNOMINMAX",
                    "/DUNICODE", "/D_UNICODE", "/DCOBJMACROS", Path(__file__).with_suffix(".c").resolve(),
                    f"/Fe:{exe}", *(f"{lib}.lib" for lib in libraries.split())], cwd=folder, check=True)
    subprocess.run([exe, clip], check=True, timeout=20)
    video, audio = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-of", "json", clip]))["streams"]
    assert video["codec_name"] == "h264" and audio["codec_name"] == "aac"
    assert abs(float(video["duration"]) - 3) < .001
    assert abs(float(audio["duration"]) - 3) < .025
    raw = subprocess.check_output([
        "ffmpeg", "-v", "error", "-xerror", "-i", clip, "-vf", "scale=16:9,format=gray",
        "-fps_mode", "passthrough", "-f", "rawvideo", "-"])
    assert len(raw) == 6 * 144
    for i in range(6):
        value = sum(raw[i*144:(i+1)*144]) / 144
        assert abs(value - 255 * (i % 2)) < 10, (i, value)
    print("Six alternating GPU frames and three seconds of AAC passed.")
