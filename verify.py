"""Headless integration checks. Only the synthetic demo is recorded."""
import json
from pathlib import Path
import subprocess
import tempfile

EXE = Path(__file__).resolve().parent / "dist" / "rec.exe"


def run(*args, code=0):
    result = subprocess.run([EXE, *args], capture_output=True, timeout=30)
    assert result.returncode == code, (result.returncode, result.stderr)
    if code == 0:
        print(result.stdout.decode().strip())


def inspect(path, fps):
    stream, = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-count_frames", "-of", "json", path
    ]))["streams"]
    assert stream["codec_name"] == "h264"
    assert (stream["width"], stream["height"]) == (1920, 1080)
    assert abs(float(stream["duration"]) - 4) < 0.04
    # A busy machine can miss presentation ticks. Report actual decoded frames.
    count = int(stream["nb_read_frames"])
    print(f"{count} decoded frames for {fps * 4} target ticks")
    assert fps * 4 * 0.9 <= count <= fps * 4
    # The sun should grow around the click and return to its initial size.
    # Sample a small patch outside its initial radius but inside the zoomed disk.
    def brightness(at):
        pixels = subprocess.check_output([
            "ffmpeg", "-v", "error", "-ss", str(at), "-i", path, "-frames:v", "1",
            "-vf", "crop=32:32:1560:430,format=gray", "-f", "rawvideo", "-"
        ])
        assert len(pixels) == 1024
        return sum(pixels) / len(pixels)
    start, zoom, end = map(brightness, [0.3, 1.7, 3.6])
    assert zoom > start + 55 and abs(end - start) < 8, (start, zoom, end)


with tempfile.TemporaryDirectory() as directory:
    output = Path(directory) / "demo \u0437\u0443\u043c.mp4"
    run(code=2)
    run("typo", output, code=2)
    run("demo", output, "0", code=2)
    run("demo", output, "301", code=2)
    run("demo", output, "bad", code=2)
    run("demo", output, "2", "50", code=2)
    run("demo", output.with_suffix(".avi"), code=2)
    assert not list(output.parent.iterdir())
    output.write_bytes(b"keep")
    run("demo", output, "1", code=1)
    assert output.read_bytes() == b"keep"
    for rate in (30, 60):
        path = output.with_name(f"{rate} {output.name}")
        run("demo", path, "4", str(rate))
        inspect(path, rate)
    print("Recorder checks passed.")
