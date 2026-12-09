#!/usr/bin/env python3
"""Independently audit immutable ArtMiner campaign receipts using Python stdlib."""
from __future__ import annotations
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import io
import json
import math
from pathlib import Path
import re
import statistics
import sys

DESCRIPTORS = ("brightness", "contrast", "entropy", "edge_density", "hierarchy",
               "anisotropy", "orientation", "symmetry", "sparsity", "colour_spread",
               "colour_entropy", "connectivity", "repetition", "coherence", "motion", "flicker")
STRATEGIES = ("archive", "quarry_baseline")


def check(condition, message):
    if not condition:
        raise ValueError(message)


def read(path, maximum=64 * 1024 * 1024):
    check(path.stat().st_size <= maximum, f"oversized input: {path}")
    text = path.read_bytes().decode("utf-8")
    check("\0" not in text, f"NUL in {path}")
    return text


def fnv(text):
    value = 14695981039346656037
    for byte in text.encode("utf-8"):
        value = ((value ^ byte) * 1099511628211) & 0xffffffffffffffff
    return f"{value:016x}"


class Tokens:
    """Exact std::quoted escaping, including real newlines in embedded recipes."""
    def __init__(self, text):
        self.text, self.position = text, 0

    def take(self):
        text = self.text
        while self.position < len(text) and text[self.position].isspace():
            self.position += 1
        check(self.position < len(text), "unexpected receipt end")
        if text[self.position] != '"':
            start = self.position
            while self.position < len(text) and not text[self.position].isspace():
                self.position += 1
            return text[start:self.position]
        self.position += 1
        result = []
        while self.position < len(text):
            char = text[self.position]
            self.position += 1
            if char == '"':
                return "".join(result)
            if char == "\\":
                check(self.position < len(text), "unfinished escape")
                char = text[self.position]
                self.position += 1
            result.append(char)
        raise ValueError("unfinished quoted field")

    def label(self, expected):
        actual = self.take()
        check(actual == expected, f"expected {expected!r}, found {actual!r}")

    def integer(self, minimum=0, maximum=2**64 - 1):
        value = int(self.take())
        check(minimum <= value <= maximum, f"integer outside [{minimum},{maximum}]")
        return value

    def real(self):
        value = float(self.take())
        check(math.isfinite(value), "nonfinite receipt")
        return value

    def done(self):
        check(not self.text[self.position:].strip(), "trailing receipt input")


def manifest_file(path):
    text, result = read(path, 8 * 1024 * 1024), {}
    t = Tokens(text)
    t.label("ARTMINER_DISCOVERY"); check(t.integer() == 1, "unsupported manifest version")
    t.label("descriptor"); check(t.integer() == 1, "unsupported descriptor version")
    for name in ("source", "catalog"):
        t.label(name); result[name] = t.take()
    t.label("seed"); result["seed"] = t.integer()
    t.label("budget"); result["count"] = t.integer(1, 4096); result["generation"] = t.integer(1, 64)
    t.label("render"); result["dimensions"] = [t.integer(1, 512), t.integer(1, 512)]
    t.label("animation"); result["sampling"] = [t.integer(0, 256), t.integer(1, 4), t.integer(1, 256)]
    t.label("radius"); result["radius"] = t.real(); result["exploration"] = t.real(); result["adaptive"] = t.integer(0, 1)
    t.label("strategy"); result["strategy"] = t.take()
    for name, maximum in (("families", 4), ("prefixes", 32)):
        t.label(name); result[name] = [t.take() for _ in range(t.integer(0, maximum))]
    for name in ("parameter-locks", "structural-locks"):
        t.label(name); result[name] = t.take()
    t.label("topology"); result["topology"] = [t.integer(), t.integer(), t.take()]
    t.label("axes")
    result["axes"] = [dict(name=t.take(), low=t.real(), high=t.real(), bins=t.integer(1, 64)) for _ in range(t.integer(1, 3))]
    t.label("constraints")
    result["constraints"] = [[t.take(), t.real(), t.real()] for _ in range(t.integer(0, 16))]
    t.label("objectives")
    result["objectives"] = [[t.take(), t.integer(0, 1)] for _ in range(t.integer(0, 4))]
    t.label("archive"); result["elite_capacity"] = t.integer(1, 4); result["duplicate_thresholds"] = [t.real(), t.real()]
    t.label("founders"); result["founders"] = [t.take() for _ in range(t.integer(1, 32))]
    t.label("identity"); result["identity"] = t.take(); t.done()
    marker = text.rfind("identity ")
    check(marker >= 0 and fnv(text[:marker]) == result["identity"], "manifest checksum mismatch")
    result["founder_source_hashes"] = [hashlib.sha256(value.encode("utf-8")).hexdigest() for value in result["founders"]]
    return result


def checkpoint_file(path, manifest):
    text = read(path)
    marker = text.rfind("checksum ")
    check(marker >= 0 and text[marker:] == "checksum " + fnv(text[:marker]) + "\n", "checkpoint checksum mismatch")
    t = Tokens(text[:marker])
    t.label("ARTMINER_DISCOVERY_CHECKPOINT"); check(t.integer() == 1, "unsupported checkpoint version")
    check(t.take() == manifest["identity"], "checkpoint manifest mismatch")
    t.label("count"); count = t.integer(0, manifest["count"])
    founders = len(manifest["founders"])
    check(count in (0, manifest["count"]) or (count >= founders and (count - founders) % manifest["generation"] == 0), "partial epoch checkpoint")
    rows = []
    for index in range(count):
        t.label("candidate")
        row = dict(index=t.integer(), generation=t.integer(), candidate_id=t.take(), operation=t.take(),
                   operation_seed=t.integer(), radius=t.real(), attempts=t.integer(0, manifest["sampling"][1]), rendered=t.integer(0, 1))
        check(row["index"] == index, "noncontiguous candidate index")
        t.label("parents")
        row["parents"] = [[t.integer(0, max(0, index - 1)), t.take()] for _ in range(t.integer(0, 2))]
        check(index > 0 or not row["parents"], "initial founder has parents")
        t.label("recipe"); recipe = t.take()
        check(len(recipe.encode("utf-8")) <= 128 * 1024, "oversized embedded recipe")
        t.label("lineage"); t.take()
        t.label("identities"); row["recipe"] = t.take(); row["render"] = t.take(); row["pixels"] = t.take()
        t.label("descriptors"); size = t.integer(0, len(DESCRIPTORS))
        check(size == (len(DESCRIPTORS) if row["rendered"] else 0), "incomplete descriptors")
        row["descriptors"] = {}
        for name in DESCRIPTORS[:size]:
            check(t.take() == name, "descriptor catalogue/order mismatch")
            value = t.real(); check(0 <= value <= 1, "descriptor outside unit interval")
            row["descriptors"][name] = value
        t.label("signature")
        for _ in range(192):
            t.integer(0, 255)
        t.label("coordinates"); row["coordinates"] = [t.integer() for _ in range(t.integer(0, len(manifest["axes"])))]
        t.label("admission"); row["admitted"] = t.integer(0, 1); row["duplicate_of"] = t.integer(-1, index - 1); row["disposition"] = t.take()
        check(bool(row["pixels"]) == bool(row["rendered"]), "pixel/render status mismatch")
        check(not row["rendered"] or row["attempts"] == manifest["sampling"][1], "incomplete successful sample")
        if row["coordinates"]:
            check(row["rendered"] and len(row["coordinates"]) == len(manifest["axes"]), "incomplete coordinates")
            calculated = []
            for axis in manifest["axes"]:
                value = row["descriptors"][axis["name"]]
                check(axis["low"] <= value <= axis["high"], "coordinates outside axis range")
                calculated.append(min(axis["bins"] - 1, int((value - axis["low"]) / (axis["high"] - axis["low"]) * axis["bins"])))
            check(calculated == row["coordinates"], "descriptor/bin mismatch")
        check(not row["admitted"] or (row["coordinates"] and row["duplicate_of"] < 0), "invalid admission")
        rows.append(row)
    t.done()
    return rows


def check_tsv(path, rows):
    reader = csv.DictReader(io.StringIO(read(path)), delimiter="\t")
    required = {"index", "generation", "operation", "operation_seed", "radius", "recipe", "render", "pixels",
                "parent_a", "parent_b", "admitted", "duplicate_of", "disposition", *DESCRIPTORS}
    check(reader.fieldnames is not None and required <= set(reader.fieldnames), "TSV columns missing")
    actual = list(reader)
    check(len(actual) == len(rows), "TSV/checkpoint count mismatch")
    for item, row in zip(actual, rows):
        for name in ("index", "generation", "operation_seed", "admitted"):
            check(int(item[name]) == row[name], f"TSV {name} mismatch")
        check(float(item["radius"]) == row["radius"], "TSV radius mismatch")
        for name in ("operation", "recipe", "render", "pixels"):
            check(item[name] == row[name], f"TSV {name} mismatch")
        check(item["duplicate_of"] == (str(row["duplicate_of"]) if row["duplicate_of"] >= 0 else ""), "TSV duplicate mismatch")
        disposition = row["disposition"].replace("\t", " ").replace("\r", " ").replace("\n", " ")
        check(item["disposition"] == disposition, "TSV disposition mismatch")
        for index, name in enumerate(("parent_a", "parent_b")):
            check(item[name] == (row["parents"][index][1] if index < len(row["parents"]) else ""), "TSV ordered parent mismatch")
        for name in DESCRIPTORS:
            check((float(item[name]) if item[name] else None) == row["descriptors"].get(name), "TSV descriptor mismatch")


def distance(left, right):
    squares = []
    for name in DESCRIPTORS:
        value = abs(left["descriptors"][name] - right["descriptors"][name])
        if name == "orientation":
            value = min(value, 1 - value)
        squares.append(value * value)
    return math.sqrt(sum(squares) / len(squares))


def metrics_for(rows, manifest):
    rendered = [row for row in rows if row["rendered"]]
    eligible = [row for row in rendered if row["coordinates"]]
    unique = [row for row in eligible if row["duplicate_of"] < 0]
    occupied = {tuple(row["coordinates"]) for row in rows if row["admitted"]}
    bins = Counter(",".join(map(str, row["coordinates"])) for row in eligible)
    pairwise = [distance(a, b) for i, a in enumerate(unique) for b in unique[i + 1:]]
    nearest = [min(distance(a, b) for j, b in enumerate(unique) if i != j) for i, a in enumerate(unique)] if len(unique) > 1 else []
    pixels = Counter(row["pixels"] for row in rendered)
    result = dict(
        committed=len(rows), budget=manifest["count"], complete=int(len(rows) == manifest["count"]),
        founder_controls=sum(row["operation"] == "founder" for row in rows),
        frame_attempts=sum(row["attempts"] for row in rows), rendered_candidates=len(rendered),
        complete_sample_frames=len(rendered) * manifest["sampling"][1],
        attempts_on_unsuccessful_candidates=sum(row["attempts"] for row in rows if not row["rendered"]),
        render_rejected_candidates=sum(row["disposition"].startswith("render-rejected:") for row in rows),
        mutation_rejected_candidates=sum(row["disposition"].startswith("mutation-rejected:") for row in rows),
        unique_pixels=len(pixels), exact_pixel_repeats=sum(value - 1 for value in pixels.values()),
        unique_mutation_pixels=len({row["pixels"] for row in rendered if row["operation"] != "founder"}),
        near_duplicates=sum(row["duplicate_of"] >= 0 for row in rows),
        initial_admissions=sum(row["admitted"] for row in rows), rejected=sum(not row["admitted"] for row in rows),
        occupied_bins=len(occupied), visited_bins=len(bins), total_bins=math.prod(axis["bins"] for axis in manifest["axes"]),
        mean_pairwise_descriptor_distance=statistics.fmean(pairwise) if pairwise else None,
        median_nearest_descriptor_distance=statistics.median(nearest) if nearest else None,
        occupied_coordinates=sorted(map(list, occupied)), bin_candidate_counts=dict(sorted(bins.items())),
        disposition_counts=dict(sorted(Counter(row["disposition"] for row in rows).items())))
    result["near_duplicate_rate"] = result["near_duplicates"] / len(rendered) if rendered else None
    result["coverage"] = len(occupied) / result["total_bins"]
    founder_pixels = {row["pixels"] for row in rendered if row["operation"] == "founder"}
    result["novel_mutation_pixels"] = len({row["pixels"] for row in rendered if row["operation"] != "founder"} - founder_pixels)
    radii = [row["radius"] for row in rows if row["operation"] != "founder"]
    result["observed_mutation_radius_min"] = min(radii) if radii else None
    result["observed_mutation_radius_max"] = max(radii) if radii else None
    return result


def summary_file(path):
    result = {}
    if path.exists():
        for line in read(path).splitlines():
            key, _, value = line.partition(" ")
            if key in {"manifest", "source", "catalog", "committed", "renders", "unique_pixels", "near_duplicates",
                       "rejected", "coverage", "elites", "complete", "wall_ms"}:
                result[key] = value.strip()
    return result


def check_summary(summary, manifest, metrics):
    check(bool(summary), "canonical run summary missing")
    for name in ("manifest", "source", "catalog"):
        check(summary.get(name) == manifest["identity" if name == "manifest" else name], f"summary {name} mismatch")
    for key, value in (("renders", "frame_attempts"), ("unique_pixels", "unique_pixels"),
                       ("near_duplicates", "near_duplicates"), ("rejected", "rejected"), ("complete", "complete")):
        check(int(summary[key]) == metrics[value], f"summary {key} mismatch")
    check(summary["coverage"] == f"{metrics['occupied_bins']}/{metrics['total_bins']}", "summary coverage mismatch")
    check(summary["committed"] == f"{metrics['committed']}/{metrics['budget']}", "summary committed mismatch")


def event_bound(events, index):
    """Observed epoch-publication time; an upper bound, never per-candidate time."""
    for event in events:
        match = re.match(r"progress (\d+)/(\d+) bins ", event.get("text", ""))
        if match and int(match.group(1)) > index:
            return float(event["elapsed_seconds"])
    return None


def audit(root, spec, actual, plan):
    directory = root / spec["id"]
    if not directory.exists() and actual.get("directory"):
        directory = Path(actual["directory"])
    manifest = manifest_file(directory / "campaign.amd")
    check(manifest["seed"] == spec["seed"], "seed differs from frozen plan")
    check(manifest["strategy"] == ("quarry" if spec["strategy"] == "quarry_baseline" else "archive"), "strategy differs from plan")
    check(manifest["source"] == plan["algorithm_source"], "algorithm source differs from plan")
    for key, expected in (("count", plan["candidate_count"]), ("generation", plan["generation_size"]),
                          ("dimensions", [plan["dimension"]] * 2), ("radius", plan["mutation_radius"]),
                          ("exploration", plan["exploration"]), ("families", plan["families"]),
                          ("elite_capacity", plan["elites_per_bin"])):
        check(manifest[key] == expected, f"{key} differs from plan")
    axes = [dict(name=parts[0], low=float(parts[1]), high=float(parts[2]), bins=int(parts[3]))
            for parts in (item.split(":") for item in plan["axes"].split(","))]
    check(manifest["axes"] == axes, "axis grid differs from plan")
    expected_objectives = [[parts[0], int(parts[1] == "max")] for parts in (item.split(":") for item in plan["objectives"].split(","))]
    check(manifest["objectives"] == expected_objectives, "objectives differ from plan")
    check(not manifest["parameter-locks"] and not manifest["structural-locks"] and not manifest["prefixes"] and not manifest["constraints"], "unplanned locks, restrictions or constraints")
    rows = checkpoint_file(directory / "campaign.amd.checkpoint", manifest)
    check_tsv(directory / "receipts.tsv", rows)
    metrics = metrics_for(rows, manifest)
    summary = summary_file(directory / "run.log")
    check_summary(summary, manifest, metrics)
    timing_path = directory / "run.timing.json"
    timing = json.loads(read(timing_path)) if timing_path.exists() else actual.get("run", {})
    check(timing.get("complete_campaign_timing", True), "resumed invocation does not measure the complete campaign")
    check(timing and int(timing["exit_code"]) == 0, "campaign process failed or timing receipt missing")
    for key in ("wall_seconds", "user_seconds", "system_seconds", "peak_rss_kib"):
        check(isinstance(timing[key], (int, float)) and math.isfinite(timing[key]) and timing[key] >= 0, f"invalid {key}")
    events = timing.get("events", [])
    last = 0.0
    for event in events:
        elapsed = float(event["elapsed_seconds"])
        check(math.isfinite(elapsed) and elapsed >= last, "nonmonotonic event clock")
        last = elapsed
    metrics.update(spec, status="complete" if metrics["complete"] else "incomplete",
                   manifest=manifest["identity"], source=manifest["source"], catalog=manifest["catalog"],
                   dimensions=manifest["dimensions"], sampling=manifest["sampling"], adaptive_radius=manifest["adaptive"],
                   measured_wall_ms=1000 * timing["wall_seconds"],
                   evaluator_wall_ms=float(summary["wall_ms"]) if "wall_ms" in summary else None,
                   cpu_ms=1000 * (timing["user_seconds"] + timing["system_seconds"]), peak_rss_kib=timing["peak_rss_kib"],
                   retained_elites=int(summary["elites"]),
                   checkpoint_sha256=hashlib.sha256((directory / "campaign.amd.checkpoint").read_bytes()).hexdigest(),
                   first_occupied_bin_available_by_seconds=event_bound(events, next(r["index"] for r in rows if r["admitted"])) if any(r["admitted"] for r in rows) else None)
    return metrics, manifest, rows, events


def compare(results, manifests):
    groups = defaultdict(dict)
    for result in results:
        groups[(result["founder"], result["seed"])][result["strategy"]] = result
    pairs = []
    for (founder, seed), group in sorted(groups.items()):
        pair = dict(founder=founder, seed=seed, status="unpaired")
        if not all(strategy in group for strategy in STRATEGIES):
            pairs.append(pair); continue
        archive, baseline = (group[strategy] for strategy in STRATEGIES)
        pair.update(archive=archive["id"], quarry_baseline=baseline["id"])
        if any(row["status"] != "complete" for row in (archive, baseline)):
            pair["status"] = "incomplete"; pairs.append(pair); continue
        left, right = manifests[archive["id"]], manifests[baseline["id"]]
        keys = ("source", "catalog", "count", "dimensions", "sampling", "radius", "axes", "constraints",
                "objectives", "elite_capacity", "duplicate_thresholds", "founder_source_hashes")
        different = [key for key in keys if left[key] != right[key]]
        check(not different, f"unmatched {founder}/{seed}: {','.join(different)}")
        pair.update(status="matched", equal_frame_attempts=archive["frame_attempts"] == baseline["frame_attempts"],
                    equal_successful_samples=archive["rendered_candidates"] == baseline["rendered_candidates"])
        for key in ("occupied_bins", "visited_bins", "unique_pixels", "near_duplicates", "frame_attempts", "cpu_ms",
                    "measured_wall_ms", "peak_rss_kib", "mean_pairwise_descriptor_distance", "median_nearest_descriptor_distance"):
            av, bv = archive.get(key), baseline.get(key)
            pair[key + "_delta"] = av - bv if av is not None and bv is not None else None
        ab, bb = set(map(tuple, archive["occupied_coordinates"])), set(map(tuple, baseline["occupied_coordinates"]))
        pair["archive_only_bins"], pair["quarry_only_bins"] = len(ab - bb), len(bb - ab)
        pairs.append(pair)
    return pairs


def rarity(results, rows, events, threshold):
    counts = {strategy: Counter() for strategy in STRATEGIES}
    reached = {strategy: Counter() for strategy in STRATEGIES}
    complete = [item for item in results if item["status"] == "complete"]
    for item in complete:
        counts[item["strategy"]].update(item["bin_candidate_counts"])
        reached[item["strategy"]].update(item["bin_candidate_counts"].keys())
    total = sum(counts["quarry_baseline"].values())
    bins = []
    for key in sorted(set(counts["archive"]) | set(counts["quarry_baseline"]), key=lambda v: tuple(map(int, v.split(",")))):
        number = counts["quarry_baseline"][key]
        frequency = number / total if total else None
        category = ("baseline-unseen" if total and number == 0 else
                    "baseline-rare-observed" if frequency is not None and frequency <= threshold else
                    "baseline-common" if total else "baseline-unavailable")
        bins.append(dict(coordinates=key, quarry_candidates=number, archive_candidates=counts["archive"][key],
                         quarry_runs=reached["quarry_baseline"][key], archive_runs=reached["archive"][key],
                         baseline_frequency=frequency, category=category))
    lookup = {item["coordinates"]: item for item in bins}
    for item in complete:
        for category, short in (("baseline-unseen", "baseline_unseen"), ("baseline-rare-observed", "baseline_rare_observed")):
            item[short + "_bins_reached"] = sum(lookup[key]["category"] == category for key in item["bin_candidate_counts"])
            first = next((row["index"] for row in rows[item["id"]] if row["coordinates"] and lookup[",".join(map(str, row["coordinates"]))]["category"] == category), None)
            item[short + "_first_index"] = first
            item[short + "_available_by_seconds"] = event_bound(events[item["id"]], first) if first is not None else None
    return bins, total


def visual_reviews(path, results, rows, events):
    if path is None:
        return
    by_id = {item["id"]: item for item in results}
    with path.open(encoding="utf-8", newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        check({"run_id", "index", "decision", "note"} <= set(reader.fieldnames or []), "review ledger needs run_id/index/decision/note")
        for review in reader:
            run_id, index = review["run_id"], int(review["index"])
            check(run_id in rows and 0 <= index < len(rows[run_id]), "visual review identifies absent candidate")
            check(review["decision"] in ("selected", "interesting", "rejected"), "unknown visual review decision")
            item = by_id[run_id]
            item.setdefault("visual_review", []).append(review)
            if review["decision"] != "rejected":
                previous = item.get("first_visually_interesting_index")
                if previous is None or index < previous:
                    item["first_visually_interesting_index"] = index
                    item["first_visually_interesting_available_by_seconds"] = event_bound(events[run_id], index)
                    item["frame_attempts_through_first_visually_interesting"] = sum(row["attempts"] for row in rows[run_id][:index + 1])


def seed_summaries(results, rows):
    grouped = defaultdict(list)
    for item in results:
        if item["status"] == "complete":
            grouped[(item["seed"], item["strategy"])].append(item)
    summaries = []
    for (seed, strategy), items in sorted(grouped.items()):
        selected_rows = [row for item in items for row in rows[item["id"]]]
        rendered = [row for row in selected_rows if row["rendered"]]
        summaries.append(dict(seed=seed, strategy=strategy, complete_runs=len(items),
                              mean_occupied_bins=statistics.fmean(item["occupied_bins"] for item in items),
                              union_occupied_bins=len({tuple(coord) for item in items for coord in item["occupied_coordinates"]}),
                              unique_pixels_across_founders=len({row["pixels"] for row in rendered}),
                              near_duplicate_rate=sum(item["near_duplicates"] for item in items) / len(rendered) if rendered else None,
                              frame_attempts=sum(item["frame_attempts"] for item in items),
                              cpu_ms=sum(item["cpu_ms"] for item in items),
                              measured_wall_ms=sum(item["measured_wall_ms"] for item in items),
                              peak_rss_kib=max(item["peak_rss_kib"] for item in items)))
    return summaries


def write_csv(path, rows):
    keys = sorted({key for row in rows for key, value in row.items() if not isinstance(value, (dict, list))})
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=keys, extrasaction="ignore")
        writer.writeheader(); writer.writerows(rows)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("campaign_root", type=Path, help="directory containing plan.json and runs.json")
    parser.add_argument("output", type=Path, help="new directory; existing output is refused")
    parser.add_argument("--reviews", type=Path, help="optional TSV run_id/index/decision/note")
    parser.add_argument("--rare-frequency", type=float, default=0.01)
    parser.add_argument("--allow-incomplete", action="store_true")
    args = parser.parse_args(argv)
    check(0 <= args.rare_frequency <= 1, "rarity threshold outside [0,1]")
    check(not args.output.exists(), "output already exists")
    root = args.campaign_root.resolve()
    plan_path = root / "plan.json"
    plan = json.loads(read(plan_path))
    stored = json.loads(read(root / "runs.json"))
    if isinstance(stored, dict):
        stored = stored["runs"]
    actual = {item["id"]: item for item in stored}
    check(len(actual) == len(stored), "duplicate runs.json IDs")
    check(set(plan["strategies"]) == set(STRATEGIES), "plan must compare archive and quarry_baseline")
    results, manifests, rows, events = [], {}, {}, {}
    expected = set()
    for founder in plan["founders"]:
        for seed in plan["seeds"]:
            for strategy in plan["strategies"]:
                run_id = f"{founder}-{seed}-{strategy}"
                expected.add(run_id)
                spec = dict(id=run_id, founder=founder, seed=seed, strategy=strategy)
                try:
                    check(run_id in actual, "planned run absent from runs.json")
                    item, manifest, receipts, timing_events = audit(root, spec, actual[run_id], plan)
                    manifests[run_id], rows[run_id], events[run_id] = manifest, receipts, timing_events
                except (OSError, ValueError, KeyError, TypeError) as error:
                    item = dict(spec, status="failed-or-missing", error=str(error))
                results.append(item)
    check(not set(actual) - expected, "runs.json contains undeclared campaigns")
    pairs = compare(results, manifests)
    bins, baseline_total = rarity(results, rows, events, args.rare_frequency)
    visual_reviews(args.reviews, results, rows, events)
    seeds = seed_summaries(results, rows)
    limitations = [
        "Receipt checksums, joins and arithmetic are independent; native recipe/lineage/pixel replay remains a separate gate.",
        "Descriptor coverage/diversity and baseline rarity do not establish artistic worth.",
        "Baseline rarity is descriptive across this declared cohort; baseline-unseen and observed-rare bins are separate.",
        "Initial admissions are historical events. Retained elite counts come from the canonical summary.",
        "Epoch events give the time a committed receipt was observed, an upper bound on candidate availability. They are not exact per-candidate render or human judgment times.",
        "Attempts on unsuccessful candidates may include successful early frames or descriptor failures; they are not all failed renderer calls.",
        "Matched candidate or frame budgets do not imply equal CPU cost. Process CPU/RSS measurements are host CPU evidence, not physical GPU or interactive frame-rate evidence.",
        "Descriptor extraction cost is not separately measured by these receipts; no value is inferred."]
    report = dict(schema="artminer.discovery-metrics.v1", plan_sha256=hashlib.sha256(plan_path.read_bytes()).hexdigest(),
                  algorithm_source=plan["algorithm_source"], rare_baseline_frequency=args.rare_frequency,
                  baseline_eligible_candidates=baseline_total, runs=results, pairs=pairs, seeds=seeds, bins=bins, limitations=limitations)
    args.output.mkdir(parents=True)
    (args.output / "metrics.json").write_text(json.dumps(report, indent=2, ensure_ascii=False, allow_nan=False) + "\n", encoding="utf-8")
    write_csv(args.output / "runs.csv", results); write_csv(args.output / "pairs.csv", pairs); write_csv(args.output / "bins.csv", bins)
    write_csv(args.output / "seed-summaries.csv", seeds)
    completed = sum(item["status"] == "complete" for item in results)
    matched = [item for item in pairs if item["status"] == "matched"]
    lines = ["# Independent discovery campaign review", "",
             f"Validated complete runs: **{completed}/{len(results)}**. Matched pairs: **{len(matched)}/{len(pairs)}**.", "",
             "Every declared run is retained, including missing or failed campaigns.", "",
             "| Founder | Seed | Status | Occupied-bin delta | Unique-pixel delta | Duplicate delta | Equal frame attempts |",
             "|---|---:|---|---:|---:|---:|---|"]
    for item in pairs:
        lines.append(f"| {item['founder']} | {item['seed']} | {item['status']} | {item.get('occupied_bins_delta', '')} | {item.get('unique_pixels_delta', '')} | {item.get('near_duplicates_delta', '')} | {item.get('equal_frame_attempts', '')} |")
    if matched:
        lines += ["", "## Paired observations", ""]
        for key in ("occupied_bins_delta", "unique_pixels_delta", "near_duplicates_delta", "cpu_ms_delta", "measured_wall_ms_delta"):
            values = [item[key] for item in matched if item.get(key) is not None]
            if values:
                lines.append(f"- {key}: median {statistics.median(values):.6g}; range [{min(values):.6g}, {max(values):.6g}].")
        lines += ["", "These are descriptive paired observations across the fixed founders and seeds; no independence-based significance claim is made."]
    lines += ["", "## Limits of interpretation", ""] + ["- " + value for value in limitations]
    (args.output / "REVIEW.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"validated {completed}/{len(results)} runs; matched {len(matched)}/{len(pairs)} pairs; {args.output}")
    for item in seeds:
        print("DISCOVERY_METRICS_SEED " + json.dumps(item, sort_keys=True))
    for item in pairs:
        print("DISCOVERY_METRICS_PAIR " + json.dumps(item, sort_keys=True))
    for item in results:
        if item["status"] != "complete":
            print(f"INCOMPLETE {item['id']}: {item.get('error', item['status'])}")
    return 0 if args.allow_incomplete or completed == len(results) else 2


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print(f"review failed: {error}", file=sys.stderr)
        raise SystemExit(2)

