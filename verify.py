"""End-to-end CLI tests. No desktop, microphone or system audio is captured."""
import json
from pathlib import Path
import subprocess
import tempfile
import time

EXE = Path(__file__).resolve().parent / "dist" / "clot.exe"


def run(*args, code=0):
    result = subprocess.run([EXE, *args], capture_output=True, timeout=30,
                            stdin=subprocess.DEVNULL)
    assert result.returncode == code, (args, result.returncode, result.stderr)
    return result.stdout


def inspect(path, fps, zoom, highlight):
    stream, = json.loads(subprocess.check_output([
        "ffprobe", "-v", "error", "-show_streams", "-count_frames", "-of", "json", path
    ]))["streams"]
    assert stream["codec_name"] == "h264"
    assert (stream["width"], stream["height"]) == (1920, 1080)
    assert abs(float(stream["duration"]) - 4) < 0.04
    count = int(stream["nb_read_frames"])
    print(f"zoom={zoom}, highlight={highlight}: {count} decoded frames for {fps * 4} target ticks")
    assert fps * 4 * 0.9 <= count <= fps * 4

    # Track the bright solar disk in decoded frames. Its center and diameter
    # must change in lockstep even at the beginning and end of a zoom.
    raw = subprocess.check_output([
        "ffmpeg", "-v", "error", "-i", path, "-vf", "fps=30,scale=480:270,format=gray",
        "-f", "rawvideo", "-"
    ])
    points = []
    for i in range(0, len(raw), 480 * 270):
        frame = raw[i:i + 480 * 270]
        row = frame[123 * 480:124 * 480]
        disk = [x for x in range(120, 420) if row[x] > 210]
        assert disk, "Missing sun"
        center = (disk[0] + disk[-1]) / 2
        # Measure diameter through the vertical center to remove chord error.
        col = frame[int(center)::480]
        ys = [y for y in range(48, 221) if col[y] > 210]
        cy = (ys[0] + ys[-1]) / 2
        diameter = ys[-1] - ys[0] + 1
        points.append((center, cy, diameter))
    for i, (x, y, diameter) in enumerate(points):
        f = (diameter - 90) / 58.5
        assert abs(x - (337 - 92.625*f)) < 4 and abs(y - (112 + 22.5*f)) < 3, (i, x, y, diameter)
        if not zoom or i < 29 or i > 98:
            assert abs(diameter - 90) <= 2, (i, diameter)
        if zoom and 50 <= i <= 70:
            assert abs(diameter - 148.5) <= 2, (i, diameter)
        if zoom and 30 < i < 48:
            assert x <= points[i-1][0] + 1, (i, x)
    # The scripted click on the sun draws a white ring only when requested.
    # Check at full resolution because scaling blends the ring with its rim.
    patch = subprocess.check_output([
        "ffmpeg", "-v", "error", "-ss", "1.10", "-i", path, "-frames:v", "1",
        "-vf", "crop=96:96:1280:400,format=gray", "-f", "rawvideo", "-"
    ])
    # The left side is clear of the system cursor in either zoom mode.
    peak = max(max(patch[y*96:y*96+48]) for y in range(96))
    assert (peak >= 245) == highlight, (highlight, peak)


def control(path, eof, live=False):
    proc = subprocess.Popen([EXE, "demo", "--duration", "7", "--control", "--json",
                             "--out", path, *(["--live-audio"] if live else [])], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    with proc:
        assert proc.stderr.readline().strip() == b"ready"
        time.sleep(.4)
        proc.stdin.write(b"0p" if live else b"p")
        proc.stdin.flush()
        assert proc.stderr.readline().strip() == b"paused"
        time.sleep(.8)
        if not eof:
            proc.stdin.write(b"r")
            proc.stdin.flush()
            assert proc.stderr.readline().strip() == b"resumed"
            time.sleep(.4)
            proc.stdin.write(b"q")
            proc.stdin.flush()
        else:
            proc.stdin.close()
            proc.stdin = None
        out, err = proc.communicate(timeout=12)
        assert proc.returncode == 0, err
        receipt = json.loads(out)
        if live:
            assert receipt["audio"] == "live"
            tracks = json.loads(subprocess.check_output([
                "ffprobe", "-v", "error", "-show_streams", "-of", "json", path]))["streams"]
            assert tracks[1]["codec_name"] == "aac"
            assert abs(float(tracks[0]["duration"]) - float(tracks[1]["duration"])) < .04
        expected = 400 if eof else 800
        assert abs(receipt["duration_ms"] - expected) < 350, receipt
        assert receipt["bytes"] == path.stat().st_size


with tempfile.TemporaryDirectory() as directory:
    output = Path(directory) / "demo \u0437\u0443\u043c.mp4"
    assert json.loads(run("doctor", "--json"))["media_foundation"]
    assert isinstance(json.loads(run("windows", "--json")), list)
    run(code=2)
    run("typo", output, code=2)
    run("demo", output, "0", code=2)
    run("demo", output, "301", code=2)
    run("demo", output, "bad", code=2)
    run("demo", output, "2", "50", code=2)
    run("demo", output.with_suffix(".avi"), code=2)
    run("record", "--json", "--control", code=2)
    run("demo", "--live-audio", code=2)
    run("record", "--display", "--window", "1", code=2)
    run("record", "--region", "0,0,0,33", code=2)
    run("record", "--window", "4294967295", code=2)
    for args in [("--duration", "nan"), ("--fps", "61"), ("--audio", "bad"),
                 ("--codec", "raw"), ("--res", "8k"), ("--out",)]:
        run("demo", *args, code=2)
    assert not list(output.parent.iterdir())
    output.write_bytes(b"keep")
    run("demo", output, "1", code=1)
    assert output.read_bytes() == b"keep"
    for zoom, highlight in [(False, False), (False, True), (True, False), (True, True)]:
        rate = 60 if zoom else 30
        path = output.with_name(f"{zoom}-{highlight} {output.name}")
        flags = (["--zoom"] if zoom else []) + (["--highlight-clicks"] if highlight else [])
        receipt = json.loads(run("demo", "--out", path, "--duration", "4", "--fps", str(rate),
                                 "--json", *flags))
        assert receipt["audio"] == "none" and receipt["path"] == str(path)
        assert receipt["frames"] + receipt["missed_ticks"] == 4*rate
        inspect(path, rate, zoom, highlight)
    control(output.with_name("finished.mp4"), False)
    control(output.with_name("closed.mp4"), True)
    control(output.with_name("live.mp4"), False, live=True)
    print("Recorder checks passed.")
