"""Create labelled playback derivatives from verified canonical PNG frames.

Developer helper only. Frames are not interpolated. Black compositing, labels,
GIF quantization, frame holds and restarting playback are presentation operations;
the original RGBA/PNG frames and explicit-tick manifest remain authoritative.
"""
import argparse
import hashlib
import json
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gallery", required=True, type=Path)
    args = parser.parse_args()
    root = args.gallery.resolve()
    report = json.loads((root / "report.json").read_text(encoding="utf-8"))
    if report["status"] != "passed":
        raise ValueError("Only a completed verified gallery may be animated")
    groups = {}
    for image in report["images"]:
        if image["category"] == "sequence-frame":
            groups.setdefault(image["id"], []).append(image)
    output = root / "derivatives" / "animations"
    output.mkdir(parents=True, exist_ok=False)
    try:
        font = ImageFont.truetype("DejaVuSans.ttf", 15)
    except OSError:
        font = ImageFont.load_default()
    receipts = []
    for identity, entries in groups.items():
        if not 1 <= len(entries) <= 256 or any(not isinstance(e["tick"], int) for e in entries):
            raise ValueError("Invalid bounded explicit-tick sequence")
        frames, durations = [], []
        for index, entry in enumerate(entries):
            path = (root / entry["png"]).resolve()
            if not path.is_relative_to(root):
                raise ValueError("Frame path leaves gallery")
            with Image.open(path) as original:
                rgba = original.convert("RGBA")
                if hashlib.sha256(rgba.tobytes()).hexdigest() != entry["rgba_sha256"]:
                    raise ValueError("Source frame raw bytes differ from verified receipt")
                black = Image.new("RGBA", rgba.size, (0, 0, 0, 255))
                black.alpha_composite(rgba)
                display = Image.new("RGB", (rgba.width, rgba.height + 40), "black")
                display.paste(black.convert("RGB"), (0, 40))
                ImageDraw.Draw(display).text((10, 11), identity + " | tick " + str(entry["tick"]),
                                            fill="white", font=font)
                frames.append(display)
            if index + 1 < len(entries):
                delta = entries[index + 1]["tick"] - entry["tick"]
                if delta <= 0:
                    raise ValueError("Playback requires strictly increasing ticks")
                durations.append(max(40, delta * 40))
            else:
                durations.append(1000)
        durations[0] = max(200, durations[0])
        apng = output / (identity + ".png")
        frames[0].save(apng, format="PNG", save_all=True, append_images=frames[1:],
                       duration=durations, loop=0, disposal=0, blend=0)
        gif = output / (identity + ".gif")
        indexed = [frame.convert("P", palette=Image.Palette.ADAPTIVE, colors=128) for frame in frames]
        indexed[0].save(gif, format="GIF", save_all=True, append_images=indexed[1:],
                        duration=durations, loop=0, disposal=2, optimize=False,
                        comment=b"Display derivative; no interpolation; playback restart is not a seamless simulation loop.")
        receipts.append({
            "id": identity, "source_observations": len(entries),
            "unique_source_rgba": len({entry["rgba_sha256"] for entry in entries}),
            "ticks": [entry["tick"] for entry in entries], "durations_ms": durations,
            "apng": apng.relative_to(root).as_posix(),
            "gif": gif.relative_to(root).as_posix(),
            "apng_sha256": hashlib.sha256(apng.read_bytes()).hexdigest(),
            "gif_sha256": hashlib.sha256(gif.read_bytes()).hexdigest(),
        })
    manifest = {"kind": "labelled presentation playback; canonical frames unchanged",
                "interpolation": False, "playback_ms_per_tick": 40, "final_hold_ms": 1000,
                "restart_is_not_seamless_simulation": True, "sequences": receipts}
    (output / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"animated_sequences": len(receipts), "output": str(output)}))


if __name__ == "__main__":
    main()
