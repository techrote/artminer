#!/usr/bin/env python3
"""Developer-only canonical gallery packaging (Python 3.10+ and Pillow).

Usage:
  python scripts/render_discovery_gallery.py --executable build/ArtMinerResearch \
    --manifest evidence/gallery-input.json --output evidence/gallery-rendered

Input: works[{id,title,recipe_path,width,height,category?}] and
sequences[{id,recipe_path,width,height,ticks[]}]. Paths are relative to --repo-root
(default: this script's repository). Requested dimensions must already be stored
in each source recipe. Polished variants therefore require explicit source .amr
files. Recipes and metadata are copied byte-for-byte, never rewritten.

Canonical RGBA and lossless straight-alpha PNG files live under canonical/.
Only derivatives/ contact sheets are composited on black. The completed
verification.json is accepted by scripts/verify-curated-works.ps1.
"""
from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError as error:
    raise SystemExit("This developer helper needs Pillow; the ArtMiner product does not.") from error


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def write_json(path: Path, data: object) -> None:
    temporary = path.with_suffix(path.suffix + ".pending")
    temporary.write_text(json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    temporary.replace(path)


def required_text(item: dict, key: str) -> str:
    value = item.get(key)
    if not isinstance(value, str) or not value.strip():
        raise ValueError(f"{key} must be nonempty text")
    return value


def integer(value: object, name: str, minimum: int, maximum: int) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or not minimum <= value <= maximum:
        raise ValueError(f"{name} must be an integer in [{minimum}, {maximum}]")
    return value


def slug(text: str) -> str:
    return re.sub(r"[^A-Za-z0-9._-]+", "-", text).strip(".-")[:60] or "untitled"


class Gallery:
    def __init__(self, args: argparse.Namespace) -> None:
        self.args = args
        self.root = args.repo_root.resolve()
        self.output = args.output.resolve()
        self.executable = args.executable.resolve(strict=True)
        self.manifest_path = args.manifest.resolve(strict=True)
        self.sources: dict[str, dict] = {}
        self.commands: list[dict] = []
        self.entries: list[dict] = []
        self.contacts: list[dict] = []
        self.started = time.perf_counter()
        self.report = {
            "schema": 1, "status": "running", "started_utc": datetime.now(timezone.utc).isoformat(),
            "renderer": str(self.executable), "renderer_sha256": sha256(self.executable.read_bytes()),
            "input_manifest_sha256": sha256(self.manifest_path.read_bytes()),
            "canonical_layout": "sRGB-encoded straight RGBA8, top-to-bottom row-major",
            "presentation": "Contact derivatives composite on black; canonical PNG retains straight alpha.",
            "failures": [], "commands": self.commands, "images": self.entries,
            "sources": self.sources, "contacts": self.contacts,
        }

    def checkpoint(self) -> None:
        self.report["elapsed_seconds"] = time.perf_counter() - self.started
        self.report["verified_image_count"] = len(self.entries)
        write_json(self.output / "report.json", self.report)

    def command(self, arguments: list[str], purpose: str) -> str:
        index = len(self.commands) + 1
        stem = self.output / "logs" / f"{index:04d}-{slug(purpose)}"
        started = time.perf_counter()
        receipt = {"arguments": [str(self.executable), *arguments], "purpose": purpose, "exit_code": None}
        self.commands.append(receipt)
        stdout, stderr = "", ""
        try:
            result = subprocess.run(receipt["arguments"], cwd=self.root, capture_output=True,
                                    text=True, encoding="utf-8", errors="replace", timeout=self.args.timeout)
            stdout, stderr = result.stdout, result.stderr
            receipt["exit_code"] = result.returncode
        except subprocess.TimeoutExpired as error:
            stdout = error.stdout or b""
            stderr = error.stderr or b""
            stdout = stdout.decode("utf-8", "replace") if isinstance(stdout, bytes) else stdout
            stderr = stderr.decode("utf-8", "replace") if isinstance(stderr, bytes) else stderr
            receipt["timed_out"] = True
            raise RuntimeError(f"{purpose} exceeded {self.args.timeout} seconds") from error
        finally:
            receipt["wall_seconds"] = time.perf_counter() - started
            stem.with_suffix(".stdout.txt").write_text(stdout, encoding="utf-8")
            stem.with_suffix(".stderr.txt").write_text(stderr, encoding="utf-8")
            receipt["stdout"] = stem.with_suffix(".stdout.txt").relative_to(self.output).as_posix()
            receipt["stderr"] = stem.with_suffix(".stderr.txt").relative_to(self.output).as_posix()
            write_json(stem.with_suffix(".json"), receipt)
            self.checkpoint()
        if receipt["exit_code"] != 0:
            raise RuntimeError(f"{purpose} exited {receipt['exit_code']}: {stderr.strip()}")
        return stdout

    def source(self, item: dict) -> dict:
        relative = required_text(item, "recipe_path")
        relative_path = Path(relative)
        if relative_path.is_absolute() or "\\" in relative:
            raise ValueError(f"recipe_path must use repository-relative forward slashes: {relative}")
        source = (self.root / relative_path).resolve(strict=True)
        if not source.is_relative_to(self.root) or not source.is_file():
            raise ValueError(f"recipe_path must name a file within the repository: {relative}")
        relative = source.relative_to(self.root).as_posix()
        width = integer(item.get("width"), "width", 1, 16384)
        height = integer(item.get("height"), "height", 1, 16384)
        if width * height > self.args.max_pixels:
            raise ValueError(f"{relative}: image exceeds --max-pixels={self.args.max_pixels}")
        if relative not in self.sources:
            raw = source.read_bytes()
            records = [line.strip().split(maxsplit=3) for line in raw.decode("utf-8-sig").splitlines()
                       if line.strip().split(maxsplit=1)[:1] == ["render"]]
            if len(records) != 1 or len(records[0]) != 4:
                raise ValueError(f"{relative}: expected one native render record")
            dimensions = [int(records[0][1]), int(records[0][2])]
            fingerprint = self.command(["validate", str(source)], f"validate-{len(self.sources):03d}").strip()
            if not re.fullmatch(r"[0-9a-fA-F]+", fingerprint):
                raise ValueError(f"{relative}: unexpected native validation fingerprint")
            if source.read_bytes() != raw:
                raise ValueError(f"Source recipe changed during validation: {relative}")
            self.sources[relative] = {"recipe_path": relative, "sha256": sha256(raw),
                                      "recipe_fingerprint": fingerprint, "width": dimensions[0], "height": dimensions[1]}
        result = self.sources[relative]
        historical = item.get("historical")
        if historical is not None:
            if not isinstance(historical, dict):
                raise ValueError(f"{relative}: historical provenance must be an object")
            if "recipe_fingerprint" in historical:
                expected = required_text(historical, "recipe_fingerprint")
                if result["recipe_fingerprint"] != expected:
                    raise ValueError(f"{relative}: historical recipe fingerprint {expected} differs from "
                                     f"validated source {result['recipe_fingerprint']}")
        if [width, height] != [result["width"], result["height"]]:
            raise ValueError(f"{relative}: requested {width}x{height}, but source stores "
                             f"{result['width']}x{result['height']}; supply an explicit resolution variant .amr")
        return result

    def copy_recipe(self, source: dict, destination: Path) -> None:
        original = self.root / source["recipe_path"]
        if sha256(original.read_bytes()) != source["sha256"]:
            raise ValueError(f"Source recipe changed: {source['recipe_path']}")
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(original, destination)
        if sha256(destination.read_bytes()) != source["sha256"]:
            raise ValueError("Copied recipe bytes do not match the source")

    def render(self, item: dict, source: dict, recipe: Path, stem: Path, tick: int | None) -> dict:
        width, height = item["width"], item["height"]
        temporary = stem.with_suffix(".pending.rgba")
        arguments = ["render", str(recipe), str(temporary), str(width), str(height)]
        if tick is not None:
            arguments.append(str(tick))
        stdout = self.command(arguments, f"render-{len(self.entries):03d}")
        matches = re.findall(r"(?m)^recipe=(\S+) pixels=(\S+) width=(\d+) height=(\d+) render_ms=([0-9.eE+-]+)\s*$", stdout)
        if len(matches) != 1:
            raise ValueError("Render did not emit exactly one native image receipt")
        fingerprint, pixels, actual_width, actual_height, milliseconds = matches[0]
        if fingerprint != source["recipe_fingerprint"] or (int(actual_width), int(actual_height)) != (width, height):
            raise ValueError("Rendered dimensions or semantic recipe identity differs from the source")
        render_ms = float(milliseconds)
        if not math.isfinite(render_ms) or render_ms < 0:
            raise ValueError("Native render timing is invalid")
        raw = temporary.read_bytes()
        if len(raw) != width * height * 4:
            raise ValueError(f"Raw RGBA byte count is {len(raw)}, expected {width * height * 4}")
        rgba_path, png_path = stem.with_suffix(".rgba"), stem.with_suffix(".png")
        temporary.replace(rgba_path)
        image = Image.frombytes("RGBA", (width, height), raw)
        pending_png = stem.with_suffix(".pending.png")
        image.save(pending_png, format="PNG", compress_level=6)
        with Image.open(pending_png) as decoded:
            if decoded.mode != "RGBA" or decoded.size != (width, height) or decoded.tobytes() != raw:
                raise ValueError("Lossless straight-alpha PNG round-trip failed")
        pending_png.replace(png_path)
        receipt = {
            "id": item["id"], "title": item.get("title", item["id"]), "category": item.get("category", "gallery"),
            "recipe_path": source["recipe_path"], "recipe_sha256": source["sha256"],
            "recipe_fingerprint": fingerprint, "pixel_fingerprint": pixels,
            "width": width, "height": height, "rgba_sha256": sha256(raw),
            "rgba_bytes": len(raw), "render_ms": render_ms, "tick": tick,
            "rgba": rgba_path.relative_to(self.output).as_posix(),
            "png": png_path.relative_to(self.output).as_posix(),
            "png_sha256": sha256(png_path.read_bytes()), "png_roundtrip_exact": True,
            "packaged_recipe": recipe.relative_to(self.output).as_posix(),
        }
        self.entries.append(receipt)
        write_json(stem.with_suffix(".json"), receipt)
        self.checkpoint()
        print(f"RENDERED {item['id']} tick={tick} {width}x{height} sha256={receipt['rgba_sha256']}", flush=True)
        return receipt

    def contact(self, entries: list[dict], name: str, title: str) -> None:
        if not entries:
            return
        side, columns, header, label = self.args.tile_side, min(self.args.columns, len(entries)), 42, 52
        rows = (len(entries) + columns - 1) // columns
        canvas = Image.new("RGB", (columns * side, header + rows * (side + label)), "black")
        draw = ImageDraw.Draw(canvas)
        try:
            font = ImageFont.truetype("DejaVuSans.ttf", 14)
        except OSError:
            font = ImageFont.load_default()

        def fit(text: str, width: int) -> str:
            while text and draw.textbbox((0, 0), text, font=font)[2] > width:
                text = text[:-1]
            return text

        draw.text((10, 10), fit(title + " | displayed on black", canvas.width - 20), fill="white", font=font)
        for index, entry in enumerate(entries):
            x, y = (index % columns) * side, header + (index // columns) * (side + label)
            with Image.open(self.output / entry["png"]) as opened:
                rgba = opened.convert("RGBA")
                # Composite before resizing; hidden RGB cannot contaminate a curation thumbnail.
                black = Image.new("RGBA", rgba.size, (0, 0, 0, 255))
                black.alpha_composite(rgba)
                thumbnail = black.convert("RGB")
                thumbnail.thumbnail((side - 12, side - 12), Image.Resampling.LANCZOS)
                canvas.paste(thumbnail, (x + (side - thumbnail.width) // 2, y + (side - thumbnail.height) // 2))
            caption = f"{index + 1:02d} | {entry['id']} | {entry['title']}"
            if entry["tick"] is not None:
                caption = f"tick {entry['tick']} | {entry['id']}"
            draw.text((x + 6, y + side + 3), fit(caption, side - 12), fill="white", font=font)
            detail = f"{entry['width']}x{entry['height']} | {entry['rgba_sha256'][:12]}"
            draw.text((x + 6, y + side + 24), fit(detail, side - 12), fill=(170, 170, 170), font=font)
        path = self.output / "derivatives" / name
        canvas.save(path, format="PNG", compress_level=6)
        self.contacts.append({"path": path.relative_to(self.output).as_posix(), "sha256": sha256(path.read_bytes()),
                              "width": canvas.width, "height": canvas.height, "image_count": len(entries)})

    def run(self) -> None:
        self.output.mkdir(parents=True, exist_ok=False)
        (self.output / "logs").mkdir()
        (self.output / "derivatives").mkdir()
        shutil.copy2(self.manifest_path, self.output / "input-manifest.json")
        self.checkpoint()
        try:
            plan = json.loads(self.manifest_path.read_text(encoding="utf-8-sig"))
            sidecars = [self.executable.parent / "artminer-build-source.txt", self.executable.parent / "SOURCE.txt"]
            sidecar = next((path for path in sidecars if path.is_file()), None)
            if sidecar is None:
                raise ValueError("Canonical renderer source sidecar is required")
            build_source = dict(line.split(" ", 1) for line in sidecar.read_text(encoding="utf-8-sig").splitlines())
            for key in ("algorithm_source", "floating_contract", "code_source"):
                if key in plan and build_source.get(key) != plan[key]:
                    raise ValueError(f"Renderer {key} does not match the gallery plan")
            self.report["build_source"] = build_source
            self.report["build_source_sha256"] = sha256(sidecar.read_bytes())
            shutil.copy2(sidecar, self.output / "SOURCE.txt")
            works, sequences = plan.get("works", []), plan.get("sequences", [])
            if not isinstance(works, list) or not isinstance(sequences, list) or not (works or sequences):
                raise ValueError("Manifest must contain nonempty works and/or sequences arrays")
            seen, sequence_ids = set(), set()
            for item in works:
                identity = required_text(item, "id")
                required_text(item, "title")
                category = item.get("category", "gallery")
                if category not in ("gallery", "selected", "polished"):
                    raise ValueError("Work category must be gallery, selected or polished")
                key = ("polished" if category == "polished" else "gallery", identity)
                if key in seen:
                    raise ValueError(f"Duplicate work identity within category: {key}")
                seen.add(key)
                self.source(item)
            for sequence in sequences:
                identity = required_text(sequence, "id")
                if identity in sequence_ids:
                    raise ValueError(f"Duplicate sequence identity: {identity}")
                sequence_ids.add(identity)
                self.source(sequence)
                ticks = sequence.get("ticks")
                if not isinstance(ticks, list) or not ticks:
                    raise ValueError("Each sequence needs a nonempty ticks array")
                for tick in ticks:
                    integer(tick, "tick", 0, 16384)
                if len(set(ticks)) != len(ticks):
                    raise ValueError(f"Duplicate sequence ticks: {identity}")
            self.report["counts"] = {
                "gallery_works": sum(item.get("category") != "polished" for item in works),
                "polished_variants": sum(item.get("category") == "polished" for item in works),
                "unique_work_ids": len({item["id"] for item in works}),
                "sequences": len(sequences), "sequence_frames": sum(len(item["ticks"]) for item in sequences),
            }
            verification = {**plan, "works": [], "sequences": []}
            gallery, polished = [], []
            for index, work in enumerate(works):
                source = self.source(work)
                category = "polished" if work.get("category") == "polished" else "gallery"
                directory = self.output / "canonical" / category / f"{index + 1:03d}-{slug(work['id'])}"
                recipe = directory / "recipe.amr"
                self.copy_recipe(source, recipe)
                receipt = self.render(work, source, recipe, directory / "image", None)
                verification["works"].append({**work, **{key: receipt[key] for key in (
                    "recipe_path", "recipe_fingerprint", "pixel_fingerprint", "rgba_sha256", "width", "height")},
                    "category": work.get("category", "gallery")})
                (polished if category == "polished" else gallery).append(receipt)
            for index, sequence in enumerate(sequences):
                source = self.source(sequence)
                directory = self.output / "canonical" / "sequences" / f"{index + 1:03d}-{slug(sequence['id'])}"
                recipe = directory / "recipe.amr"
                self.copy_recipe(source, recipe)
                frames = []
                for tick in sequence["ticks"]:
                    frame_item = {**sequence, "category": "sequence-frame"}
                    frames.append(self.render(frame_item, source, recipe, directory / f"tick-{tick:010d}", tick))
                verification["sequences"].append({
                    **sequence, "recipe_path": source["recipe_path"], "recipe_fingerprint": source["recipe_fingerprint"],
                    "frames": [{key: frame[key] for key in ("tick", "width", "height", "rgba_sha256", "pixel_fingerprint")}
                               for frame in frames]})
                self.contact(frames, f"sequence-{index + 1:03d}-{slug(sequence['id'])}.png", sequence["id"])
            self.contact(gallery, "gallery-contact.png", f"{len(gallery)} selected works")
            self.contact(polished, "polished-contact.png", f"{len(polished)} polished variants")
            for relative, source in self.sources.items():
                if sha256((self.root / relative).read_bytes()) != source["sha256"]:
                    raise ValueError(f"Source recipe changed during campaign: {relative}")
            gallery_hashes: dict[str, list[str]] = {}
            for entry in gallery:
                gallery_hashes.setdefault(entry["rgba_sha256"], []).append(entry["id"])
            self.report["counts"]["unique_gallery_pixel_identities"] = len(gallery_hashes)
            self.report["exact_duplicate_gallery_groups"] = [ids for ids in gallery_hashes.values() if len(ids) > 1]
            self.report["native_render_ms"] = sum(entry["render_ms"] for entry in self.entries)
            verification["render_contract"] = "stored observation for works; explicit absolute ticks for sequence frames"
            verification["renderer_sha256"] = self.report["renderer_sha256"]
            write_json(self.output / "verification.json", verification)
            self.report["verification_manifest_sha256"] = sha256((self.output / "verification.json").read_bytes())
            self.report["status"] = "passed"
        except Exception as error:
            self.report["status"] = "failed"
            self.report["failures"].append({"type": type(error).__name__, "message": str(error)})
            raise
        finally:
            self.report["completed_utc"] = datetime.now(timezone.utc).isoformat()
            self.checkpoint()


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--executable", required=True, type=Path, help="ArtMinerResearch executable")
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path, help="Fresh output directory; existing evidence is never overwritten")
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[1])
    parser.add_argument("--timeout", type=int, default=900, help="Maximum seconds per native invocation")
    parser.add_argument("--max-pixels", type=int, default=16_777_216, help="Per-image allocation bound")
    parser.add_argument("--tile-side", type=int, default=256)
    parser.add_argument("--columns", type=int, default=4)
    args = parser.parse_args()
    try:
        integer(args.timeout, "--timeout", 1, 3600)
        integer(args.max_pixels, "--max-pixels", 1, 268_435_456)
        integer(args.tile_side, "--tile-side", 64, 1024)
        integer(args.columns, "--columns", 1, 16)
        gallery = Gallery(args)
        gallery.run()
        print(json.dumps({"status": "passed", "output": str(gallery.output), **gallery.report["counts"]}), flush=True)
        return 0
    except Exception as error:
        print(f"gallery error: {error}", file=sys.stderr, flush=True)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
