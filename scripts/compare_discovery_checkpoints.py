#!/usr/bin/env python3
"""Report exact first differing receipt between two identically manifested archives.

Forensic read-only comparison. This never accepts, repairs or resumes an archive.
Exit0 means identical checkpoints, exit1 means a difference, exit2 invalid inputs.
"""
from __future__ import annotations
import argparse
import difflib
import hashlib
import importlib.util
import json
from pathlib import Path
import sys


def embedded(review, path):
    tokens = review.Tokens(review.read(path))
    recipes, lineages, signatures = [], [], []
    while True:
        token = tokens.take()
        if token == "recipe":
            recipes.append(tokens.take())
        elif token == "lineage":
            lineages.append(tokens.take())
        elif token == "signature":
            signatures.append([tokens.integer(0, 255) for _ in range(192)])
        elif token == "checksum":
            tokens.take(); tokens.done(); break
    return recipes, lineages, signatures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("observed", type=Path)
    parser.add_argument("report", type=Path)
    args = parser.parse_args()
    spec = importlib.util.spec_from_file_location("review", Path(__file__).with_name("review_discovery_campaigns.py"))
    review = importlib.util.module_from_spec(spec); spec.loader.exec_module(review)
    require = review.check
    require(not args.report.exists(), "refusing to overwrite an existing comparison report")
    manifests = [review.manifest_file(p) for p in (args.reference, args.observed)]
    require(args.reference.read_bytes() == args.observed.read_bytes(), "comparison requires byte-identical manifests")
    paths = [p.with_name(p.name + ".checkpoint") for p in (args.reference, args.observed)]
    rows = [review.checkpoint_file(p, m) for p, m in zip(paths, manifests)]
    require(len(rows[0]) == len(rows[1]), "comparison requires equal committed candidate counts")
    raw = [embedded(review, p) for p in paths]
    for entries, data in zip(rows, raw):
        require(len(entries) == len(data[0]) == len(data[1]) == len(data[2]), "embedded recipe/AML/signature count mismatch")
        for row, signature in zip(entries, data[2]):
            row["image_signature"] = signature
    differing = []
    for i, (a, b) in enumerate(zip(rows[0], rows[1])):
        if a != b or raw[0][0][i] != raw[1][0][i] or raw[0][1][i] != raw[1][1][i]:
            differing.append(i)
    identical = paths[0].read_bytes() == paths[1].read_bytes()
    require(not identical or not differing, "internal difference accounting mismatch")
    report = {
        "schema": "artminer.discovery-checkpoint-first-difference.v1",
        "purpose": "Forensic comparison, not native archive acceptance or repair.",
        "manifest": manifests[0]["identity"], "source": manifests[0]["source"],
        "candidate_count": len(rows[0]),
        "reference_manifest_path": str(args.reference),
        "observed_manifest_path": str(args.observed),
        "manifest_sha256": hashlib.sha256(args.reference.read_bytes()).hexdigest(),
        "reference_checkpoint_sha256": hashlib.sha256(paths[0].read_bytes()).hexdigest(),
        "observed_checkpoint_sha256": hashlib.sha256(paths[1].read_bytes()).hexdigest(),
        "checkpoint_bytes_identical": identical,
        "differing_indices": differing,
        "first_difference": None,
    }
    if differing:
        i = differing[0]
        a, b = rows[0][i], rows[1][i]
        report["first_difference"] = {
            "index": i,
            "fields": {key: {"reference": a.get(key), "observed": b.get(key)}
                       for key in sorted(set(a) | set(b)) if a.get(key) != b.get(key)},
            "reference_recipe": raw[0][0][i], "observed_recipe": raw[1][0][i],
            "reference_lineage": raw[0][1][i], "observed_lineage": raw[1][1][i],
            "recipe_diff": "".join(difflib.unified_diff(raw[0][0][i].splitlines(True),
                raw[1][0][i].splitlines(True), fromfile="recorded-recipe", tofile="observed-recipe")),
            "lineage_diff": "".join(difflib.unified_diff(raw[0][1][i].splitlines(True),
                raw[1][1][i].splitlines(True), fromfile="recorded-lineage", tofile="observed-lineage")),
            "reference_parent_recipes": [raw[0][0][p[0]] for p in a["parents"]],
            "observed_parent_recipes": [raw[1][0][p[0]] for p in b["parents"]],
        }
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n",
                           encoding="utf-8", newline="\n")
    print("CHECKPOINT_DIAGNOSTIC " + json.dumps({
        "manifest": report["manifest"], "checkpoint_bytes_identical": identical,
        "candidate_count": report["candidate_count"], "differing_candidates": len(differing),
        "first_differing_index": differing[0] if differing else None, "report": str(args.report),
    }, sort_keys=True))
    if differing:
        print(report["first_difference"]["recipe_diff"], end="")
        print(report["first_difference"]["lineage_diff"], end="")
    return 0 if identical else 1


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print("checkpoint diagnostic error: " + str(error), file=sys.stderr)
        raise SystemExit(2)
