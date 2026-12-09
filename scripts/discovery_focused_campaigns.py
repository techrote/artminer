#!/usr/bin/env python3
"""Rerun exactly two frozen focused discovery experiments with native C++.

Developer research evidence only. Search, complete sampled-frame replay and
editable specimen reconstruction are native. Windows replay is a separate gate.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import sys

from discovery_campaigns import measured, presentation, write_json
from discovery_profile_transition import source_identity
from review_discovery_campaigns import (
    manifest_file, checkpoint_file, check_tsv, metrics_for, summary_file, check_summary,
)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def axes(text):
    return [dict(name=value[0], low=float(value[1]), high=float(value[2]), bins=int(value[3]))
            for value in (part.split(":") for part in text.split(","))]


def objectives(text):
    return [[value[0], int(value[1] == "max")] for value in
            (part.split(":") for part in text.split(","))]


def validate_config(actual, spec, plan):
    defaults, sampling = plan["resolved_native_defaults"], spec["sampling"]
    expected = {
        "source": plan["algorithm_source"], "seed": spec["seed"], "count": spec["candidate_count"],
        "generation": defaults["generation"], "dimensions": [spec["dimension"]] * 2,
        "sampling": [sampling["first_tick"], sampling["frame_count"], sampling["tick_stride"]],
        "radius": spec["mutation_radius"], "exploration": defaults["exploration"], "adaptive": 1,
        "strategy": "archive", "families": spec["families"], "prefixes": spec["allowed_prefixes"],
        "parameter-locks": ";".join("p/" + lock.replace(":", "/") for lock in sorted(spec["parameter_locks"])),
        "structural-locks": ";".join("n/" + node for node in sorted(spec["structural_locks"])),
        "topology": [defaults["topology_operator_version"], defaults["topology_budget"], "64/128/32"],
        "axes": axes(spec["axes"]),
        "constraints": [[value[0], float(value[1]), float(value[2])]
                        for value in (part.split(":") for part in spec["constraints"])],
        "objectives": objectives(spec["objectives"]), "elite_capacity": defaults["elites_per_bin"],
        "duplicate_thresholds": [defaults["duplicate_descriptor_distance"], defaults["duplicate_image_distance"]],
    }
    for name, value in expected.items():
        require(actual[name] == value, "Native focused manifest differs from frozen plan: " + name)
    require(len(actual["founders"]) == 1, "Focused campaign must have exactly one declared founder.")


def replay_counts(result, rows):
    indices, verified, unrendered, rejected, replayed = [], 0, 0, 0, 0
    for event in result["events"]:
        text = event["text"]
        if text.startswith("replayed "):
            parts = text.split()
            require(len(parts) == 4 and parts[3] in ("sampled-pixels-verified", "no-recorded-render"),
                    "Unexpected native replay record.")
            index = int(parts[1])
            require(0 <= index < len(rows), "Replay index outside checkpoint.")
            row = rows[index]
            require(parts[2] == row["recipe"], "Replay recipe identity differs from checkpoint.")
            sampled = parts[3] == "sampled-pixels-verified"
            require(sampled == bool(row["rendered"]), "Replay pixel marker differs from checkpoint render status.")
            indices.append(index)
            verified += sampled
            unrendered += not sampled
            replayed += 1
        elif text.startswith("rejected "):
            parts = text.split(" ", 2)
            require(len(parts) == 3, "Malformed rejected-mutation replay record.")
            index = int(parts[1])
            require(0 <= index < len(rows), "Rejected replay index outside checkpoint.")
            row = rows[index]
            require(not row["rendered"] and row["disposition"].startswith("mutation-rejected:")
                    and parts[2] == row["disposition"],
                    "Native rejected-mutation record differs from checkpoint disposition.")
            indices.append(index)
            unrendered += 1
            rejected += 1
    require(indices == list(range(len(rows))), "Independent replay omitted or reordered candidate receipts.")
    return {"verified_sampled_candidates": verified, "unrendered_candidate_receipts": unrendered,
            "mutation_rejection_receipts": rejected, "replayed_recipe_receipts": replayed}


def prepare_founder(root, campaigns, directory, spec, plan):
    founder = directory / "founder.amr"
    source = spec["founder"]
    provenance = {"selection": source}
    expected_fingerprint = None
    if source["kind"] == "campaign-dump":
        origin = campaigns / source["campaign"]
        manifest = manifest_file(origin / "campaign.amd")
        require(manifest["source"] == plan["algorithm_source"], "Parent campaign uses a different source profile.")
        rows = checkpoint_file(origin / "campaign.amd.checkpoint", manifest)
        require(len(rows) == manifest["count"] and source["index"] < len(rows),
                "Parent campaign is incomplete or selected index is missing.")
        parent = rows[source["index"]]
        require(parent["rendered"], "Predeclared parent has no successful recorded sample.")
        original = campaigns / source["relative_path"]
        require(original.is_file(), "Predeclared parent recipe is missing from discovery-dump all.")
        expected_fingerprint = parent["recipe"]
        history = directory / "parent-provenance"
        history.mkdir()
        # Distinct basename avoids confusing the two focused manifests with their source campaign.
        for source_name, saved_name in (
                ("campaign.amd", "parent.amd"), ("campaign.amd.checkpoint", "parent.amd.checkpoint"),
                ("receipts.tsv", "parent-receipts.tsv")):
            shutil.copyfile(origin / source_name, history / saved_name)
        provenance.update(parent_manifest=manifest["identity"], parent_recipe=parent["recipe"],
                          parent_sample_pixels=parent["pixels"], ordered_parent_identities=parent["parents"],
                          source_manifest_sha256=digest(origin / "campaign.amd"),
                          source_checkpoint_sha256=digest(origin / "campaign.amd.checkpoint"))
    elif source["kind"] == "frozen-recipe":
        original = root / source["relative_path"]
    else:
        raise ValueError("Unknown frozen founder kind.")
    shutil.copyfile(original, founder)
    require(founder.read_bytes() == original.read_bytes(), "Founder copy differs from the frozen bytes.")
    provenance.update(source_path=str(original), founder_sha256=digest(founder))
    write_json(directory / "founder-provenance.json", provenance)
    return founder, provenance, expected_fingerprint


def run_one(exe, root, campaigns, output, spec, plan):
    directory = output / spec["id"]
    directory.mkdir()
    record = {"id": spec["id"], "status": "failed", "plan": spec, "stages": {},
              "presentation": plan["presentation_policy"]}
    record_path = directory / "verification.json"

    def run(command, name):
        result = measured(command, directory, name)
        record["stages"][name] = result
        write_json(record_path, record)
        require(result["exit_code"] == 0, name + " failed; preserved native log contains the diagnostic.")
        return result

    try:
        founder, provenance, parent_fingerprint = prepare_founder(root, campaigns, directory, spec, plan)
        record["founder_provenance"] = provenance
        validated = run([exe, "validate", str(founder)], "validate-founder")
        identities = [item["text"] for item in validated["events"] if item["text"].strip()]
        require(len(identities) == 1 and len(identities[0]) == 32, "Unexpected native founder validation identity.")
        require(parent_fingerprint is None or identities[0] == parent_fingerprint,
                "Dumped parent recipe differs from its immutable source receipt.")
        record["founder_recipe_fingerprint"] = identities[0]

        campaign = directory / "campaign.amd"
        create = [exe, "discovery", "create", str(founder), str(campaign),
                  str(spec["candidate_count"]), str(spec["seed"]), str(spec["dimension"]), *spec["cli_options"]]
        run(create, "create")
        manifest = manifest_file(campaign)
        validate_config(manifest, spec, plan)
        record["run"] = run([exe, "discovery", "run", str(campaign), str(spec["workers"])], "run")
        rows = checkpoint_file(directory / "campaign.amd.checkpoint", manifest)
        require(len(rows) == spec["candidate_count"], "Focused campaign did not commit its complete budget.")
        require(rows[0]["recipe"] == identities[0], "Founder control identity changed.")
        metrics = metrics_for(rows, manifest)
        check_summary(summary_file(directory / "run.log"), manifest, metrics)
        require(metrics["frame_attempts"] <= spec["maximum_sample_frame_attempts"],
                "Focused campaign exceeded its declared frame-attempt budget.")

        receipts = directory / "receipts.tsv"
        run([exe, "discovery", "receipts", str(campaign), str(receipts)], "receipts")
        check_tsv(receipts, rows)
        checkpoint_hash = digest(directory / "campaign.amd.checkpoint")
        replay = run([exe, "discovery", "replay", str(campaign), "all", "--pixels"], "independent-replay")
        counts = replay_counts(replay, rows)
        require(counts["verified_sampled_candidates"] == metrics["rendered_candidates"],
                "Verified sample count differs from rendered candidate receipts.")
        record.update(counts)
        record["verified_sample_frames"] = counts["verified_sampled_candidates"] * spec["sampling"]["frame_count"]
        require(digest(directory / "campaign.amd.checkpoint") == checkpoint_hash,
                "Read-only replay modified the checkpoint.")

        rendered = [row for row in rows if row["rendered"]]
        topology = [row for row in rendered if row["operation"] == "topology" and row["parents"]
                    and row["recipe"] != row["parents"][0][1]]
        metrics.update(
            rendered_topology_edits=len(topology),
            topology_edits_with_changed_sample_pixels=sum(
                row["pixels"] != rows[row["parents"][0][0]]["pixels"] for row in topology),
            candidates_with_nonzero_motion=sum(row["descriptors"]["motion"] > 0 for row in rendered),
            maximum_motion=max((row["descriptors"]["motion"] for row in rendered), default=0.0),
            maximum_flicker=max((row["descriptors"]["flicker"] for row in rendered), default=0.0),
            contact_observation="stored recipe observation" if spec["sampling"]["mode"] == "stored"
                                else "first explicit sampled frame only: tick " + str(spec["sampling"]["first_tick"]),
            timing_note="run.timing.json measures generation only; replay and presentation invocations are separate.",
        )
        write_json(directory / "metrics.json", metrics)
        record["metrics"] = metrics
        record["stages"]["presentation-all"] = presentation(exe, campaign, directory, "all")
        require(record["stages"]["presentation-all"]["exit_code"] == 0, "Native specimen dump failed.")
        dumped = list((directory / "images-all").glob("*.amr"))
        require(len(dumped) == metrics["rendered_candidates"], "Specimen dump omitted rendered candidates.")
        (directory / "CONTACT-OBSERVATION.txt").write_text(
            metrics["contact_observation"] + "\n" + plan["presentation_policy"] + "\n", encoding="utf-8")
        require(digest(founder) == provenance["founder_sha256"], "Search modified its frozen founder.")
        record.update(status="verified", checkpoint_sha256=checkpoint_hash,
                      native_research_sample_replay=True, native_windows_replay="separate qualification gate")
    except (OSError, ValueError, KeyError, TypeError, RuntimeError) as error:
        record["error"] = str(error)
    write_json(record_path, record)
    print("FOCUSED_CAMPAIGN " + json.dumps({
        "id": spec["id"], "status": record["status"], "candidates": spec["candidate_count"],
        "frame_attempts": record.get("metrics", {}).get("frame_attempts"),
        "rendered_topology_edits": record.get("metrics", {}).get("rendered_topology_edits"),
        "candidates_with_nonzero_motion": record.get("metrics", {}).get("candidates_with_nonzero_motion"),
        "error": record.get("error"),
    }, sort_keys=True), flush=True)
    return record


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--campaigns", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[1]
    plan_path = root / "docs/artistic-discovery-001/focused-campaign-plan.json"
    plan = json.loads(plan_path.read_text(encoding="utf-8"))
    require(plan["format"] == "artminer-focused-campaigns-1" and len(plan["campaigns"]) == 2,
            "Expected exactly the two predeclared focused experiments.")
    exe, campaigns, output = args.exe.resolve(), args.campaigns.resolve(), args.output.resolve()
    sidecar, source = source_identity(exe, plan)
    output.mkdir(parents=True, exist_ok=False)
    shutil.copyfile(plan_path, output / "plan.json")
    shutil.copyfile(sidecar, output / "build-source.txt")
    write_json(output / "machine.json", {
        "platform": platform.platform(), "cpu_count": os.cpu_count(), "build_source": source,
        "executable_sha256": digest(exe), "plan_sha256": digest(plan_path),
        "measurement": "Existing discovery_campaigns.measured: process wait4 user/system CPU and Linux ru_maxrss; wall and buffered pipe events.",
        "note": "Research host CPU evidence. Native Windows all-sample replay remains separate.",
    })
    records = []
    for spec in plan["campaigns"]:
        records.append(run_one(str(exe), root, campaigns, output, spec, plan))
        write_json(output / "runs.json", records)
    require(all(item["status"] == "verified" for item in records),
            "One or more focused experiments failed; every planned attempt and diagnostic is preserved.")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, TypeError, RuntimeError) as error:
        print("Focused discovery evidence failed: " + str(error), file=sys.stderr)
        raise SystemExit(2)
