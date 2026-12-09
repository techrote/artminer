#!/usr/bin/env python3
"""Measure and independently replay a frozen study under the corrected FP profile.

Research/CI helper only. Historical source manifests are read-only and never
rebased in place. All image pixels and semantic identities come from native C++.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

CONTRACT = "separate-multiply-add-v1"
HISTORICAL_CODE_SOURCE = "b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87"


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def write_json(path, value):
    temporary = path.with_suffix(path.suffix + ".pending")
    temporary.write_text(json.dumps(value, indent=2, ensure_ascii=False, allow_nan=False) + "\n",
                         encoding="utf-8")
    temporary.replace(path)


def source_identity(exe, plan):
    sidecars = [exe.parent / "artminer-build-source.txt", exe.parent / "SOURCE.txt"]
    sidecar = next((path for path in sidecars if path.is_file()), None)
    require(sidecar is not None, "Executable source sidecar is missing.")
    source = {}
    for line in sidecar.read_text(encoding="utf-8-sig").splitlines():
        key, separator, value = line.partition(" ")
        require(separator and key not in source, "Malformed or duplicate build-source entry.")
        source[key] = value.strip()
    require(source.get("floating_contract") == CONTRACT, "Unexpected executable floating-point policy.")
    require(source.get("code_source") == HISTORICAL_CODE_SOURCE,
            "Algorithm code changed; this is not the declared compiler-profile transition.")
    require(source.get("algorithm_source") == plan["algorithm_source"],
            "Executable algorithm-source identity differs from the current frozen plan.")
    require(re.fullmatch(r"[0-9a-f]{64}", source["algorithm_source"]) is not None,
            "Invalid algorithm-source identity.")
    require(re.fullmatch(r"[0-9a-f]{40}", source.get("git_head", "")) is not None,
            "Build commit identity is missing.")
    return sidecar, source


def checked_records(report, manifest, executable_hash, verified=False):
    specimens, records = manifest["specimens"], report["records"]
    require(report["dimension"] == manifest["dimension"], "Observation dimensions changed.")
    require(report["rendered"] == len(specimens) and report["rejected"] == 0,
            "Every declared specimen must render successfully.")
    require(report["executable_sha256"] == executable_hash, "Study used a different executable.")
    require(len(records) == len(specimens), "Study omitted or duplicated records.")
    for specimen, record in zip(specimens, records):
        require(record["id"] == specimen["id"] and record["returncode"] == 0,
                "Study specimen order or success state changed.")
        require(record["width"] == manifest["dimension"] and record["height"] == manifest["dimension"],
                "Rendered dimensions differ from the frozen study.")
        receipt = record["receipt"]
        require(re.fullmatch(r"[0-9a-f]{16}", receipt.get("pixels", "")) is not None,
                "Native pixel receipt is missing.")
        require(re.fullmatch(r"[0-9a-f]{32}", receipt.get("recipe", "")) is not None,
                "Native recipe identity is missing.")
        historical_recipe = specimen.get("expected_recipe_fingerprint")
        require(not historical_recipe or receipt["recipe"] == historical_recipe,
                "Unchanged recipe has a different semantic identity: " + specimen["id"])
        if verified:
            require(record.get("verified") is True, "Strict-profile replay failed: " + specimen["id"])
    require(not report["verification_failures"], "Study reports verification failures.")
    return records


def invoke(helper, exe, manifest, output, source, log, verify=False):
    command = [sys.executable, str(helper), "--exe", str(exe), "--manifest", str(manifest),
               "--output", str(output), "--source", source["git_head"]]
    if verify:
        command.append("--verify")
    with log.open("wb") as stream:
        result = subprocess.run(command, stdout=stream, stderr=subprocess.STDOUT)
    require(result.returncode == 0, "Study process failed; inspect " + str(log))
    return read_json(output / "manifest.json")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--manifest", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[1]
    exe, manifest_path, output = args.exe.resolve(), args.manifest.resolve(), args.output.resolve()
    plan = read_json(root / "docs/artistic-discovery-001/campaign-plan.json")
    sidecar, source = source_identity(exe, plan)
    manifest = read_json(manifest_path)
    require(manifest.get("format") == "artminer-system-studies-1", "Unsupported study format.")
    require(1 <= len(manifest["specimens"]) <= 64, "Study requires 1..64 explicit specimens.")
    require(re.fullmatch(r"[a-z0-9-]+", manifest["name"]) is not None, "Unsafe study name.")
    original_hash, executable_hash = digest(manifest_path), digest(exe)
    output.mkdir(parents=True, exist_ok=False)
    (output / "historical-study.json").write_bytes(manifest_path.read_bytes())
    (output / "build-source.txt").write_bytes(sidecar.read_bytes())
    report = {
        "format": "artminer-fp-profile-transition-1", "status": "in-progress",
        "study": manifest["name"], "historical_manifest_sha256": original_hash,
        "historical_identity_policy": "Historical expected pixels remain unchanged and are not strict-profile goldens.",
        "current_build_source": source, "source_sidecar_sha256": digest(sidecar),
        "current_executable_sha256": executable_hash,
        "recipe_policy": "Exact embedded recipes, dimensions and explicit ticks are preserved.",
        "visual_review": "New pixels need inspection; numerical replay is not artistic admission.",
    }
    report_path = output / "transition.json"
    write_json(report_path, report)
    try:
        helper = root / "scripts/discovery_system_studies.py"
        observed = invoke(helper, exe, manifest_path, output / "observed", source,
                          output / "observation.log")
        records = checked_records(observed, manifest, executable_hash)
        derived = {
            "format": manifest["format"], "name": manifest["name"] + "-" + CONTRACT,
            "dimension": manifest["dimension"], "owner_artistic_admission": False,
            "measurement_profile": source, "historical_manifest_sha256": original_hash,
            "visual_review_status": "Awaiting review of newly measured strict-profile pixels.",
            "specimens": [],
        }
        comparisons = []
        for specimen, record in zip(manifest["specimens"], records):
            receipt = record["receipt"]
            measured = {
                "id": specimen["id"], "recipe": specimen["recipe"],
                "expected_pixels": receipt["pixels"],
                "expected_recipe_fingerprint": receipt["recipe"],
            }
            if "execution_tick" in specimen:
                measured["execution_tick"] = specimen["execution_tick"]
            derived["specimens"].append(measured)
            old_pixels = specimen.get("expected_pixels")
            comparisons.append({
                "id": specimen["id"], "recipe_text_sha256": hashlib.sha256(specimen["recipe"].encode("utf-8")).hexdigest(),
                "execution_tick": specimen.get("execution_tick"), "stored_observation": "execution_tick" not in specimen,
                "historical_recipe": specimen.get("expected_recipe_fingerprint"),
                "current_recipe": receipt["recipe"], "historical_pixels": old_pixels,
                "current_pixels": receipt["pixels"],
                "pixel_identity_changed": old_pixels != receipt["pixels"] if old_pixels else None,
            })
        strict_path = output / "strict-study.json"
        write_json(strict_path, derived)
        report.update(status="measured", comparisons=comparisons,
                      strict_manifest_sha256=digest(strict_path))
        write_json(report_path, report)
        replay = invoke(helper, exe, strict_path, output / "replayed", source,
                        output / "replay.log", verify=True)
        checked_records(replay, derived, executable_hash, verified=True)
        require(digest(manifest_path) == original_hash, "Historical source manifest changed.")
        require(digest(exe) == executable_hash and digest(sidecar) == report["source_sidecar_sha256"],
                "Executable or source sidecar changed during qualification.")
        report.update(
            status="verified", observed=len(records), strict_profile_replayed=len(replay["records"]),
            historical_recipe_checks=sum(bool(item.get("expected_recipe_fingerprint")) for item in manifest["specimens"]),
            historical_pixel_comparisons=sum(item["historical_pixels"] is not None for item in comparisons),
            changed_historical_pixel_identities=sum(item["pixel_identity_changed"] is True for item in comparisons),
            new_measurements_without_historical_pixels=sum(item["historical_pixels"] is None for item in comparisons),
            observation_manifest_sha256=digest(output / "observed/manifest.json"),
            replay_manifest_sha256=digest(output / "replayed/manifest.json"),
        )
        write_json(report_path, report)
        print("FP_PROFILE_STUDY " + json.dumps({
            "study": manifest["name"], "status": report["status"], "observed": report["observed"],
            "replayed": report["strict_profile_replayed"],
            "changed_historical_pixels": report["changed_historical_pixel_identities"],
            "new_measurements": report["new_measurements_without_historical_pixels"],
            "algorithm_source": source["algorithm_source"], "output": str(output),
        }, sort_keys=True), flush=True)
        return 0
    except (OSError, ValueError, KeyError, TypeError) as error:
        report.update(status="failed", error=str(error))
        write_json(report_path, report)
        raise


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print("FP-profile transition failed: " + str(error), file=sys.stderr)
        raise SystemExit(2)
