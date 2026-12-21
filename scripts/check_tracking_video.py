"""Replay a single Smart Click against a clip. Requires FFmpeg and OpenAMKRunner."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runner", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("video", type=Path)
    parser.add_argument("--ffmpeg", default=shutil.which("ffmpeg"))
    parser.add_argument("--start", default="44")
    parser.add_argument("--frames", type=int, default=141)
    args = parser.parse_args()
    if not args.ffmpeg:
        parser.error("Provide the FFmpeg executable via --ffmpeg.")
    project = json.loads(args.project.read_text(encoding="utf-8-sig"))
    actions = project["actions"]
    if len(actions) != 1 or actions[0]["type"] != "SearchPicture" or not actions[0].get("enabled", True):
        parser.error("Expected one enabled SearchPicture step.")
    params = actions[0]["params"]
    interval = int(params.get("trackIntervalMs", 50))
    if not 10 <= interval <= 1000:
        parser.error("Frame interval must be 10–1000 ms.")
    samples = 2 if params.get("onlyMoving") else 1
    duration = (args.frames - samples) * interval
    if not 10 <= duration <= 60000:
        parser.error("Choose a frame count corresponding to 10–60000 ms of tracking.")
    # Extend only a private copy. Missing the target must fail the check.
    params.update(trackMs=duration, clickOnFound=False, moveOnFound=True, onNotFound="stop")
    with tempfile.TemporaryDirectory(prefix="OpenAMK-") as tmp:
        folder = Path(tmp)
        local = folder / "test.oamk"
        local.write_text(json.dumps(project, ensure_ascii=False), encoding="utf-8")
        subprocess.run([args.ffmpeg, "-nostdin", "-loglevel", "error", "-ss", args.start,
                        "-i", str(args.video.resolve()), "-vf", f"fps=1000/{interval}",
                        "-frames:v", str(args.frames), "-start_number", "0", "f%05d.png"],
                       cwd=folder, check=True)
        cmd = [str(args.runner.resolve()), "--dry-run", "--verbose", local.name]
        for i in range(args.frames):
            name = f"f{i:05d}.png"
            if not (folder / name).is_file():
                parser.error(f"Video ended at frame {i}.")
            cmd.extend(["--frame", name])
        result = subprocess.run(cmd, check=False, cwd=folder)
        if result.returncode:
            raise SystemExit(result.returncode)
        print(f"Tracking check passed for {args.frames} frames at {interval} ms intervals.")


if __name__ == "__main__":
    main()
