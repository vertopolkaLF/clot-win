"""Check two synthetic sources, AAC and mux timing. Run in an x64 Native Tools prompt."""
from array import array
import json
from pathlib import Path
import subprocess
import tempfile

with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "audio.exe"
    output = Path(folder) / "test.mp4"
    subprocess.run(["cl", "/nologo", "/std:c17", "/O2", Path(__file__).with_suffix(".c").resolve(),
                    "/Fo:audio.obj", f"/Fe:{exe}", "ole32.lib", "mfplat.lib", "mfreadwrite.lib",
                    "mfuuid.lib"], cwd=folder, check=True)
    subprocess.run([exe, output], check=True, timeout=20)
    video, audio = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-of", "json", output
    ]))["streams"]
    assert audio["codec_name"] == "aac" and int(audio["sample_rate"]) == 48000
    assert audio["channels"] == 2 and video["codec_name"] == "h264"
    assert abs(float(video["duration"]) - float(audio["duration"])) < .025
    pcm = array("h", subprocess.check_output([
        "ffmpeg", "-v", "error", "-i", output, "-map", "0:a", "-f", "s16le", "-"
    ]))

    def levels(seconds):
        i = int(seconds*48000)*2
        return [sum(abs(v) for v in pcm[i+ch:i+9600:2])/4800 for ch in (0, 1)]

    assert min(levels(.2)) > 2000
    left, right = levels(.6)
    assert left > 2000 and right > left * 1.5
    assert max(levels(1.0)) < 100
    left, right = levels(1.6)
    assert left < 100 and right > 5000
    print("Audio mixing, silence, channel layout and AAC timing passed.")
