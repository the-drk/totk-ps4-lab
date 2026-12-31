"""Generate original silent audio and a test pattern, then replay decoded timing."""
from decimal import Decimal, ROUND_CEILING
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def run():
    ffmpeg, ffprobe, clock_contract = sys.argv[1:]
    with tempfile.TemporaryDirectory() as work:
        media = Path(work) / "synthetic.mkv"
        subprocess.run([
            ffmpeg, "-nostdin", "-v", "error", "-f", "lavfi",
            "-i", "testsrc2=size=64x64:rate=30000/1001:duration=1.9", "-f", "lavfi",
            "-i", "anullsrc=r=48000:cl=stereo:d=2", "-c:v", "libvpx-vp9",
            "-threads:v", "1", "-c:a", "libopus", media,
        ], check=True)
        report = json.loads(subprocess.check_output([
            ffprobe, "-v", "error", "-show_frames", "-show_streams", "-show_entries",
            "stream=codec_name,codec_type,sample_rate,channels:frame=media_type,best_effort_timestamp_time,nb_samples",
            "-of", "json", media,
        ]))
        streams = {stream["codec_type"]: stream for stream in report["streams"]}
        audio = streams["audio"]
        assert audio["codec_name"] == "opus" and int(audio["sample_rate"]) == 48000 and audio["channels"] == 2
        assert streams["video"]["codec_name"] == "vp9"
        frames = report["frames"]
        first_audio = next(frame for frame in frames if frame["media_type"] == "audio")
        origin = Decimal(first_audio["best_effort_timestamp_time"])
        audio_sizes = [frame["nb_samples"] for frame in frames if frame["media_type"] == "audio"]
        pts_ticks = [
            int(((Decimal(frame["best_effort_timestamp_time"]) - origin) * 48000)
                .to_integral_value(rounding=ROUND_CEILING))
            for frame in frames if frame["media_type"] == "video"
        ]
        assert pts_ticks and 0 <= pts_ticks[0] <= 48
        timeline = "\n".join(map(str, [len(pts_ticks), *pts_ticks, *audio_sizes])) + "\n"
        subprocess.run([clock_contract, "--decoded-timeline"], input=timeline, text=True, check=True)


if __name__ == "__main__":
    run()
