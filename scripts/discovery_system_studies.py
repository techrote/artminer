"""Render bounded system studies with the actual canonical C++ evaluator.

This is a developer/CI evidence helper. The shipped Windows application never
uses Python. Recipes and rejected attempts remain in the output alongside exact
receipts; contact-sheet layout adds presentation labels only.
"""
import argparse
import base64
import hashlib
import importlib.util
import json
import pathlib
import re
import subprocess
import time

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True)
    parser.add_argument("--manifest", required=True)
    parser.add_argument("--output", required=True)
    parser.add_argument("--dimension", type=int)
    parser.add_argument("--source", help="Actual executable source commit when reusing a prior CI binary")
    parser.add_argument("--verify", action="store_true", help="Require all recorded pixel/recipe identities to replay")
    args = parser.parse_args()
    root = pathlib.Path(__file__).resolve().parents[1]
    manifest_path = pathlib.Path(args.manifest)
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("format") != "artminer-system-studies-1":
        raise ValueError("unsupported study format")
    dimension = args.dimension or int(manifest["dimension"])
    if dimension < 1 or dimension > 1024:
        raise ValueError("study dimensions must be within 1..1024")
    specimens = manifest["specimens"]
    if not specimens or len(specimens) > 64:
        raise ValueError("study requires 1..64 explicit specimens")
    if args.verify and (dimension != manifest["dimension"] or
                        any(not item.get("expected_pixels") for item in specimens)):
        raise ValueError("verification requires the recorded dimensions and pixel identities for every specimen")
    name = manifest.get("name", manifest_path.stem)
    if not re.fullmatch(r"[a-z0-9-]+", name):
        raise ValueError("study name must be a portable identifier")
    identifiers = [item["id"] for item in specimens]
    if len(set(identifiers)) != len(identifiers) or any(
            not re.fullmatch(r"[a-z0-9-]+", value) for value in identifiers):
        raise ValueError("study specimen identifiers must be distinct portable names")
    output = pathlib.Path(args.output)
    output.mkdir(parents=True, exist_ok=False)
    layout_spec = importlib.util.spec_from_file_location("artminer_study_layout", root / "scripts/discovery_studies.py")
    layout = importlib.util.module_from_spec(layout_spec)
    layout_spec.loader.exec_module(layout)
    records = []
    verification_failures = 0
    for index, specimen in enumerate(specimens):
        stem = f"{index+1:02d}-" + specimen["id"]
        recipe = output / (stem + ".amr")
        recipe.write_text(specimen["recipe"], encoding="utf-8")
        ppm_path = output / (stem + ".ppm")
        command = [args.exe, "render", str(recipe), str(ppm_path), str(dimension), str(dimension)]
        if "execution_tick" in specimen:
            tick = specimen["execution_tick"]
            if not isinstance(tick, int) or tick < 0 or tick > 512:
                raise ValueError("explicit study tick must be within 0..512")
            command.append(str(tick))
        start = time.perf_counter()
        try:
            result = subprocess.run(command, text=True, capture_output=True, timeout=30)
            returncode, stdout, stderr = result.returncode, result.stdout, result.stderr
        except subprocess.TimeoutExpired:
            returncode, stdout, stderr = 124, "", "bounded study wall-time limit of 30 seconds reached"
        record = {key: value for key, value in specimen.items() if key != "recipe"}
        record.update(index=index+1, command=command, recipe=str(recipe), returncode=returncode,
                      stdout=stdout, stderr=stderr, elapsed_ms=(time.perf_counter()-start)*1000)
        if returncode == 0:
            width, height, pixels = layout.ppm(ppm_path)
            png_path = output / (stem + ".png")
            png_path.write_bytes(layout.png_bytes(width, height, pixels))
            receipt = dict(re.findall(r"([a-z_]+)=([^ ]+)", stdout.strip()))
            record.update(ppm=str(ppm_path), png=str(png_path), width=width, height=height, receipt=receipt)
            if args.verify:
                matches = receipt.get("pixels") == specimen["expected_pixels"]
                expected_recipe = specimen.get("expected_recipe_fingerprint")
                if expected_recipe:
                    matches = matches and receipt.get("recipe") == expected_recipe
                record["verified"] = matches
                verification_failures += int(not matches)
            print("SYSTEM_STUDY_RENDERED", name, specimen["id"], stdout.strip(), flush=True)
        else:
            verification_failures += int(args.verify)
            print("SYSTEM_STUDY_REJECTED", name, specimen["id"], stderr.strip(), flush=True)
        records.append(record)
    good = [record for record in records if record["returncode"] == 0]
    source_diff = subprocess.check_output(["git", "diff", "HEAD", "--binary"], cwd=root)
    (output / "source-changes.patch").write_bytes(source_diff)
    source = args.source or subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=root, text=True).strip()
    report = {
        "format": "artminer-system-study-evidence-1", "study": name,
        "kind": "canonical CPU render evidence; contact layout is presentation only",
        "source_commit": source, "source_diff_sha256": hashlib.sha256(source_diff).hexdigest(),
        "executable_sha256": hashlib.sha256(pathlib.Path(args.exe).read_bytes()).hexdigest(),
        "manifest_sha256": hashlib.sha256(manifest_path.read_bytes()).hexdigest(),
        "dimension": dimension, "owner_artistic_admission": False,
        "rendered": len(good), "rejected": len(records)-len(good),
        "unique_canonical_pixels": len({record["receipt"]["pixels"] for record in good}),
        "verification_failures": verification_failures, "records": records,
        "contact_order": [record["id"] for record in good],
    }
    (output / "manifest.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    (output / "study-specification.json").write_bytes(manifest_path.read_bytes())
    if good:
        # Contact images are bounded presentation copies. Full PNG/PPM and their
        # canonical receipts above remain untouched, including during replay.
        contact = good
        contact_dimension = min(dimension, 192)
        if dimension > contact_dimension:
            contact_directory = output / "contact"
            contact_directory.mkdir()
            contact = []
            for record in good:
                width, height, pixels = layout.ppm(pathlib.Path(record["ppm"]))
                reduced = bytearray(contact_dimension * contact_dimension * 3)
                for y in range(contact_dimension):
                    sy = min(height-1, int((y+0.5)*height/contact_dimension))
                    for x in range(contact_dimension):
                        sx = min(width-1, int((x+0.5)*width/contact_dimension))
                        source_offset = (sy*width+sx)*3
                        target_offset = (y*contact_dimension+x)*3
                        reduced[target_offset:target_offset+3] = pixels[source_offset:source_offset+3]
                destination = contact_directory / (record["id"] + ".ppm")
                header = f"P6\n{contact_dimension} {contact_dimension}\n255\n".encode("ascii")
                destination.write_bytes(header + reduced)
                preview = dict(record)
                preview.update(ppm=str(destination), width=contact_dimension, height=contact_dimension)
                contact.append(preview)
        data = layout.contact_sheet(contact, output / (name + ".png"))
        print("ARTMINER_IMAGE_BEGIN", name)
        print("ARTMINER_IMAGE_DATA " + base64.b64encode(data).decode("ascii"))
        print("ARTMINER_IMAGE_END", name)
    print("SYSTEM_STUDY_CONTACT_ORDER", name, json.dumps(report["contact_order"]))
    print("SYSTEM_STUDY_SUMMARY", name, "rendered", len(good), "rejected", len(records)-len(good),
          "unique", report["unique_canonical_pixels"], "verification_failures", verification_failures)
    if not good or verification_failures:
        raise SystemExit(1)

if __name__ == "__main__":
    main()
