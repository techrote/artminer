#!/usr/bin/env python3
"""Run the frozen ArtMiner campaign plan with the packaged native Windows CLI.

Developer/CI evidence only. Python and ctypes are not product dependencies.
Generation, mutation, rendering, descriptors, checkpointing and replay are native.
"""
from __future__ import annotations

import argparse
import csv
import ctypes
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import threading
import time

POLL_SECONDS = 0.005
MEASUREMENT_METHOD = {
    "platform": "Windows native CPU",
    "cpu": "GetProcessTimes on CPython Popen's retained process handle after exit; "
           "100 ns user/kernel counters include all process threads, exclude descendants.",
    "memory": "GetProcessMemoryInfo.PeakWorkingSetSize on the same retained handle, "
              "sampled immediately, every requested 5 ms while alive, and once after exit. "
              "The maximum successfully observed native peak is retained.",
    "peak_rss_kib": "Compatibility field for review_discovery_campaigns.py: "
                    "observed Windows PeakWorkingSetSize / 1024, not Unix ru_maxrss.",
    "limits": [
        "Windows scheduling may delay the requested 5 ms polls; actual maximum gap is recorded.",
        "A peak after the last successful query can be missed if memory queries fail after exit.",
        "Working set includes resident mapped/shared pages; it is not private bytes or a memory ceiling.",
        "CPU and working set cover the launched ArtMiner process, not this Python observer or descendants.",
        "The observer adds host work; native CPU excludes it. Both strategies use the same observation method.",
        "Pipe events are receipt-observation times; native CRT buffering may delay every progress line.",
        "Wall time includes process startup and stdout draining; no GPU or interactive UI rate is measured.",
        "A resumed generation invocation excludes prior attempts; all attempts are retained separately.",
    ],
}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write_json(path, value):
    pending = path.with_suffix(path.suffix + ".pending")
    pending.write_text(json.dumps(value, indent=2, ensure_ascii=False, allow_nan=False) + "\n",
                       encoding="utf-8")
    pending.replace(path)


class WindowsCounters:
    """Use explicit pointer-sized ctypes declarations; never borrow a PID later."""
    def __init__(self):
        require(sys.platform == "win32", "This helper requires native Windows.")
        require(platform.python_implementation() == "CPython",
                "Retained Popen process-handle measurement requires CPython.")
        from ctypes import wintypes

        class FileTime(ctypes.Structure):
            _fields_ = [("low", wintypes.DWORD), ("high", wintypes.DWORD)]

        class ProcessMemoryCounters(ctypes.Structure):
            _fields_ = [
                ("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
                ("PeakWorkingSetSize", ctypes.c_size_t),
                ("WorkingSetSize", ctypes.c_size_t),
                ("QuotaPeakPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPagedPoolUsage", ctypes.c_size_t),
                ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t),
                ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                ("PagefileUsage", ctypes.c_size_t),
                ("PeakPagefileUsage", ctypes.c_size_t),
            ]

        self.FileTime, self.Memory, self.HANDLE = FileTime, ProcessMemoryCounters, wintypes.HANDLE
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self.psapi = ctypes.WinDLL("psapi", use_last_error=True)
        self.kernel.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(FileTime)] * 4
        self.kernel.GetProcessTimes.restype = wintypes.BOOL
        self.psapi.GetProcessMemoryInfo.argtypes = [
            wintypes.HANDLE, ctypes.POINTER(ProcessMemoryCounters), wintypes.DWORD]
        self.psapi.GetProcessMemoryInfo.restype = wintypes.BOOL

    def handle(self, process):
        # Popen retains this handle after poll()/wait(). Do not close it ourselves.
        require(hasattr(process, "_handle"), "CPython Popen did not expose its retained Windows handle.")
        return self.HANDLE(int(process._handle))

    def memory(self, handle):
        memory = self.Memory()
        memory.cb = ctypes.sizeof(memory)
        if not self.psapi.GetProcessMemoryInfo(handle, ctypes.byref(memory), memory.cb):
            return None, ctypes.get_last_error()
        return int(memory.PeakWorkingSetSize), None

    def cpu(self, handle):
        created, exited, kernel, user = (self.FileTime() for _ in range(4))
        if not self.kernel.GetProcessTimes(handle, ctypes.byref(created), ctypes.byref(exited),
                                           ctypes.byref(kernel), ctypes.byref(user)):
            return None, ctypes.get_last_error()
        seconds = lambda item: ((int(item.high) << 32) | int(item.low)) / 10_000_000.0
        return {"user_seconds": seconds(user), "system_seconds": seconds(kernel)}, None


def attempt_paths(directory, stem):
    attempts = directory / "attempts"
    attempts.mkdir(exist_ok=True)
    number = 1
    while any((attempts / f"{stem}-{number:04d}{suffix}").exists()
              for suffix in (".log", ".timing.json")):
        number += 1
    return number, attempts / f"{stem}-{number:04d}.log", attempts / f"{stem}-{number:04d}.timing.json"


def measured(command, directory, stem, counters, timeout):
    number, log_path, timing_path = attempt_paths(directory, stem)
    started = time.perf_counter()
    events, reader_errors, memory_errors = [], [], {}
    peak, samples, peak_time, last_sample, maximum_gap = None, 0, None, None, 0.0
    cpu, cpu_error, launch_error = None, None, None
    timed_out, interrupted, exit_code = False, False, None

    def elapsed():
        return time.perf_counter() - started

    def sample_memory(handle):
        nonlocal peak, samples, peak_time, last_sample, maximum_gap
        stamp = elapsed()
        if last_sample is not None:
            maximum_gap = max(maximum_gap, stamp - last_sample)
        last_sample = stamp
        value, error = counters.memory(handle)
        if error is not None:
            memory_errors[str(error)] = memory_errors.get(str(error), 0) + 1
        else:
            samples += 1
            if peak is None or value > peak:
                peak, peak_time = value, stamp

    # Binary logs preserve native output exactly; event text is decoded only for the metrics helper.
    with log_path.open("wb") as log:
        try:
            process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                       stdin=subprocess.DEVNULL, bufsize=0,
                                       creationflags=subprocess.CREATE_NO_WINDOW)
        except OSError as error:
            launch_error = str(error)
            log.write(("PROCESS_START_ERROR " + launch_error + "\n").encode("utf-8"))
        else:
            handle = counters.handle(process)

            def drain():
                try:
                    for line in iter(process.stdout.readline, b""):
                        log.write(line)
                        log.flush()
                        events.append({"elapsed_seconds": elapsed(),
                                       "text": line.decode("utf-8", errors="replace").rstrip("\r\n")})
                except (OSError, ValueError) as error:
                    reader_errors.append(str(error))

            reader = threading.Thread(target=drain, name="ArtMiner-native-log", daemon=True)
            reader.start()
            try:
                sample_memory(handle)
                while process.poll() is None:
                    if elapsed() >= timeout:
                        timed_out = True
                        process.kill()
                        break
                    time.sleep(POLL_SECONDS)
                    sample_memory(handle)
                exit_code = process.wait()
            except KeyboardInterrupt:
                interrupted = True
                process.kill()
                exit_code = process.wait()
            finally:
                # GetProcessTimes remains queryable after exit through the retained handle.
                cpu, cpu_error = counters.cpu(handle)
                sample_memory(handle)
                reader.join(timeout=10)
                if reader.is_alive():
                    reader_errors.append("stdout reader did not finish within 10 seconds after process exit")
                else:
                    process.stdout.close()

    result = {
        "command": command, "attempt": number, "exit_code": exit_code,
        "wall_seconds": elapsed(), "events": events,
        "user_seconds": cpu["user_seconds"] if cpu else None,
        "system_seconds": cpu["system_seconds"] if cpu else None,
        "peak_rss_kib": peak / 1024.0 if peak is not None else None,
        "peak_working_set_bytes": peak, "peak_sample_elapsed_seconds": peak_time,
        "memory_successful_samples": samples, "memory_query_error_counts": memory_errors,
        "cpu_query_error": cpu_error, "poll_interval_requested_seconds": POLL_SECONDS,
        "maximum_memory_poll_gap_seconds": maximum_gap,
        "measurement_complete": cpu is not None and peak is not None and peak > 0,
        "measurement_method": MEASUREMENT_METHOD,
        "stdout_event_timing": "Observed pipe lines; CRT buffering can delay publication observations.",
        "timeout_seconds": timeout, "timed_out": timed_out, "interrupted": interrupted,
        "launch_error": launch_error, "reader_errors": reader_errors,
        "log": str(log_path), "timing": str(timing_path),
    }
    write_json(timing_path, result)
    shutil.copyfile(log_path, directory / (stem + ".log"))
    write_json(directory / (stem + ".timing.json"), result)
    if interrupted:
        raise KeyboardInterrupt
    return result


def stage_ok(result):
    return (result.get("exit_code") == 0 and not result.get("timed_out")
            and not result.get("launch_error") and not result.get("reader_errors"))


def parse_source(path):
    values = {}
    for line in path.read_text(encoding="utf-8-sig").splitlines():
        name, separator, value = line.partition(" ")
        require(separator and name not in values, f"Malformed or duplicate SOURCE.txt entry: {line!r}")
        values[name] = value.strip()
    require(re.fullmatch(r"[0-9a-f]{64}", values.get("algorithm_source", "")),
            "SOURCE.txt has no valid algorithm source identity.")
    require(bool(values.get("git_head")), "SOURCE.txt has no build commit identity.")
    return values


def read_plan(path):
    plan = json.loads(path.read_text(encoding="utf-8"))
    require(plan.get("version") == 1, "Unsupported frozen campaign plan version.")
    require(plan.get("strategies") == ["archive", "quarry_baseline"], "Unexpected campaign strategies/order.")
    require(all(re.fullmatch(r"[A-Za-z0-9_-]+", item) for item in plan["founders"]),
            "Unsafe founder path in plan.")
    identities = [f"{founder}-{seed}-{strategy}" for founder in plan["founders"]
                  for seed in plan["seeds"] for strategy in plan["strategies"]]
    require(len(identities) == 36 and len(set(identities)) == 36,
            "This helper requires the complete frozen 36-campaign plan.")
    require(1 <= plan["candidate_count"] <= 4096 and 1 <= plan["dimension"] <= 512,
            "Campaign bounds exceed the native limits.")
    return plan


def create_command(exe, founder, campaign, seed, strategy, plan):
    command = [
        str(exe), "discovery", "create", str(founder), str(campaign),
        str(plan["candidate_count"]), str(seed), str(plan["dimension"]),
        "--radius", str(plan["mutation_radius"]), "--exploration", str(plan["exploration"]),
        "--generation", str(plan["generation_size"]), "--families", ",".join(plan["families"]),
        "--axes", plan["axes"], "--objectives", plan["objectives"],
        "--elites", str(plan["elites_per_bin"]),
    ]
    if strategy == "quarry_baseline":
        command.append("--baseline")
    return command


def summary_complete(result, count):
    lines = [item["text"] for item in result.get("events", [])]
    return f"committed {count}/{count}" in lines and "complete 1" in lines


def replay_counts(result, receipts):
    indices, verified, unrendered, rejected, replayed = [], 0, 0, 0, 0
    try:
        if [int(row["index"]) for row in receipts] != list(range(len(receipts))):
            return None
        for event in result.get("events", []):
            text = event["text"]
            if text.startswith("replayed "):
                parts = text.split()
                if len(parts) != 4 or parts[3] not in ("sampled-pixels-verified", "no-recorded-render"):
                    return None
                index = int(parts[1])
                if not 0 <= index < len(receipts):
                    return None
                row = receipts[index]
                sampled = parts[3] == "sampled-pixels-verified"
                if parts[2] != row["recipe"] or sampled != bool(row["pixels"]):
                    return None
                indices.append(index)
                verified += sampled
                unrendered += not sampled
                replayed += 1
            elif text.startswith("rejected "):
                parts = text.split(" ", 2)
                if len(parts) != 3:
                    return None
                index = int(parts[1])
                if not 0 <= index < len(receipts):
                    return None
                row = receipts[index]
                if row["pixels"] or not row["disposition"].startswith("mutation-rejected:") or parts[2] != row["disposition"]:
                    return None
                indices.append(index)
                unrendered += 1
                rejected += 1
    except (ValueError, KeyError, TypeError):
        return None
    if indices != list(range(len(receipts))):
        return None
    return {"verified_sampled_candidates": verified, "unrendered_candidate_receipts": unrendered,
            "mutation_rejection_receipts": rejected, "replayed_recipe_receipts": replayed}


def publish_record(output, records, record):
    records.append(record)
    write_json(output / "runs.json", records)
    run = record.get("run", {})
    summary = {key: record[key] for key in ("id", "founder", "seed", "strategy", "status")}
    summary.update(
        run_exit=run.get("exit_code"), wall_seconds=run.get("wall_seconds"),
        user_seconds=run.get("user_seconds"), system_seconds=run.get("system_seconds"),
        peak_working_set_bytes=run.get("peak_working_set_bytes"),
        native_recorded_pixel_replay=record.get("native_recorded_pixel_replay_complete", False),
        verified_sampled_candidates=record.get("verified_sampled_candidates"),
        unrendered_candidate_receipts=record.get("unrendered_candidate_receipts"),
        error=record.get("error"),
    )
    print("WINDOWS_CAMPAIGN_RUN " + json.dumps(summary, sort_keys=True), flush=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path, help="ArtMiner.exe in an extracted portable package")
    parser.add_argument("--output", required=True, type=Path, help="new evidence directory")
    parser.add_argument("--plan", type=Path, default=Path("docs/artistic-discovery-001/campaign-plan.json"))
    parser.add_argument("--resume", action="store_true", help="continue with the identical binary and frozen inputs")
    parser.add_argument("--timeout", type=float, default=600.0, help="maximum seconds per native invocation")
    args = parser.parse_args(argv)
    require(1 <= args.timeout <= 3600, "Timeout must be between 1 and 3600 seconds.")
    counters = WindowsCounters()
    root = Path(__file__).resolve().parents[1]
    plan_path = args.plan if args.plan.is_absolute() else root / args.plan
    plan = read_plan(plan_path)
    exe, output = args.exe.resolve(), args.output.resolve()
    require(exe.is_file() and exe.name.lower() == "artminer.exe", "Expected packaged ArtMiner.exe.")
    source_path = exe.parent / "SOURCE.txt"
    source = parse_source(source_path)
    require(source["algorithm_source"] == plan["algorithm_source"],
            "Packaged executable algorithm source differs from the frozen plan.")
    source_bytes, exe_hash = source_path.read_bytes(), sha256(exe)
    frozen = root / "docs/artistic-discovery-001/founders"
    founder_hashes = {name: sha256(frozen / (name + ".amr")) for name in plan["founders"]}

    output.mkdir(parents=True, exist_ok=args.resume)
    old_records = {}
    if args.resume and (output / "machine.json").exists():
        previous = json.loads((output / "machine.json").read_text(encoding="utf-8"))
        require(previous["executable_sha256"] == exe_hash and previous["build_source"] == source,
                "Resume refused: executable/source identity changed.")
        require(previous["founder_sha256"] == founder_hashes, "Resume refused: frozen founder bytes changed.")
    if (output / "plan.json").exists():
        require(json.loads((output / "plan.json").read_text(encoding="utf-8")) == plan,
                "Resume refused: frozen campaign plan changed.")
    if (output / "runs.json").exists():
        prior = json.loads((output / "runs.json").read_text(encoding="utf-8"))
        old_records = {item["id"]: item for item in prior}
        require(len(old_records) == len(prior), "Duplicate run identities in prior evidence.")
    write_json(output / "plan.json", plan)
    (output / "SOURCE.txt").write_bytes(source_bytes)
    founders = output / "founders"
    founders.mkdir(exist_ok=True)
    for name in plan["founders"]:
        destination = founders / (name + ".amr")
        if destination.exists():
            require(sha256(destination) == founder_hashes[name], "Preserved founder differs from frozen input.")
        else:
            shutil.copyfile(frozen / (name + ".amr"), destination)
    machine = {
        "platform": platform.platform(), "processor": platform.processor(), "cpu_count": os.cpu_count(),
        "python": platform.python_version(), "python_pointer_bits": ctypes.sizeof(ctypes.c_void_p) * 8,
        "executable_sha256": exe_hash, "build_source": source,
        "source_txt_sha256": hashlib.sha256(source_bytes).hexdigest(),
        "plan_sha256": sha256(output / "plan.json"), "plan_source_sha256": sha256(plan_path),
        "founder_sha256": founder_hashes,
        "measurement_method": MEASUREMENT_METHOD,
        "canonical_scope": "Native Windows package; Linux research campaigns are separate retained evidence.",
        "note": "No physical GPU, display calibration, owner artistic admission or interactive throughput claim.",
    }
    # Preserve first-session identity and record every resumed observer session separately.
    if not (output / "machine.json").exists():
        write_json(output / "machine.json", machine)
    sessions = output / "sessions"
    sessions.mkdir(exist_ok=True)
    session_number = 1
    while (sessions / f"observer-{session_number:04d}.json").exists():
        session_number += 1
    write_json(sessions / f"observer-{session_number:04d}.json", machine)

    records = []
    for founder in plan["founders"]:
        for seed in plan["seeds"]:
            for strategy in plan["strategies"]:
                identity = f"{founder}-{seed}-{strategy}"
                directory = output / identity
                directory.mkdir(exist_ok=True)
                campaign = directory / "campaign.amd"
                checkpoint = directory / "campaign.amd.checkpoint"
                record = {
                    "id": identity, "founder": founder, "seed": seed, "strategy": strategy,
                    "directory": str(directory), "status": "failed", "observer_session": session_number,
                    "canonical_platform": "Windows native CPU",
                    "native_lineage_replay_complete": False, "native_recorded_pixel_replay_complete": False,
                }
                try:
                    previous = old_records.get(identity, {})
                    if not campaign.exists():
                        record["create"] = measured(create_command(exe, founders / (founder + ".amr"),
                            campaign, seed, strategy, plan), directory, "create", counters, args.timeout)
                        require(stage_ok(record["create"]), "Native manifest creation failed.")
                    elif (directory / "create.timing.json").exists():
                        record["create"] = json.loads((directory / "create.timing.json").read_text(encoding="utf-8"))
                    campaign_hash = sha256(campaign)
                    source_lines = [line for line in campaign.read_text(encoding="utf-8").splitlines()
                                    if line.startswith("source ")]
                    require(source_lines == ['source "' + plan["algorithm_source"] + '"'],
                            "Native manifest source differs from the frozen algorithm.")
                    reusable = (previous.get("status") == "complete"
                                and stage_ok(previous.get("run", {})))
                    if reusable:
                        require(previous.get("campaign_sha256") == campaign_hash and checkpoint.exists()
                                and previous.get("checkpoint_sha256") == sha256(checkpoint),
                                "Completed campaign/checkpoint changed; refusing silent resume.")
                        record["run"] = previous["run"]
                        record["generation_reused"] = True
                        record["fresh_generation_measurement"] = previous.get("fresh_generation_measurement", False)
                    else:
                        continuing = checkpoint.exists()
                        record["run"] = measured([str(exe), "discovery", "run", str(campaign),
                                                  str(plan["workers"])],
                                                 directory, "run", counters, args.timeout)
                        record["generation_reused"] = False
                        record["fresh_generation_measurement"] = not continuing and record["run"]["attempt"] == 1
                    record["run"]["complete_campaign_timing"] = record["fresh_generation_measurement"]
                    write_json(directory / "run.timing.json", record["run"])
                    require(stage_ok(record["run"]), "Native campaign execution failed.")
                    require(record["run"]["measurement_complete"], "Windows process measurement was incomplete.")
                    require(summary_complete(record["run"], plan["candidate_count"]),
                            "Native campaign did not report the complete frozen candidate budget.")
                    record["campaign_sha256"] = campaign_hash
                    record["checkpoint_sha256"] = sha256(checkpoint)

                    # Each export gets a new destination; all prior receipt copies survive resume.
                    receipt_number = 1
                    receipts_history = directory / "receipt-exports"
                    receipts_history.mkdir(exist_ok=True)
                    receipts = receipts_history / f"receipts-{receipt_number:04d}.tsv"
                    while receipts.exists():
                        receipt_number += 1
                        receipts = receipts_history / f"receipts-{receipt_number:04d}.tsv"
                    record["receipts"] = measured([str(exe), "discovery", "receipts", str(campaign), str(receipts)],
                                                 directory, "receipts", counters, args.timeout)
                    require(stage_ok(record["receipts"]), "Native receipt export failed.")
                    with receipts.open(encoding="utf-8", newline="") as stream:
                        receipt_rows = list(csv.DictReader(stream, delimiter="\t"))
                        require(len(receipt_rows) == plan["candidate_count"],
                                "Native receipt count differs from the frozen budget.")
                    recorded_sampled_candidates = sum(bool(row["pixels"]) for row in receipt_rows)
                    shutil.copyfile(receipts, directory / "receipts.tsv")
                    record["receipts_sha256"] = sha256(receipts)

                    # Always rerun a separate native process, including on --resume.
                    record["replay"] = measured([str(exe), "discovery", "replay", str(campaign), "all", "--pixels"],
                                               directory, "replay", counters, args.timeout)
                    counts = replay_counts(record["replay"], receipt_rows)
                    require(stage_ok(record["replay"]) and counts is not None,
                            "Independent native lineage/pixel/descriptor replay failed or omitted candidates.")
                    require(counts["verified_sampled_candidates"] == recorded_sampled_candidates,
                            "Replay verified-pixel count differs from rendered receipt count.")
                    record.update(counts)
                    require(record["checkpoint_sha256"] == sha256(checkpoint),
                            "Read-only receipt/replay changed the checkpoint.")
                    record["native_lineage_replay_complete"] = True
                    record["native_recorded_pixel_replay_complete"] = True
                    record["status"] = "complete"
                except (OSError, ValueError, KeyError, TypeError) as error:
                    record["error"] = str(error)
                publish_record(output, records, record)

    require(len(records) == 36, "Missing planned campaign.")
    failures = [item["id"] for item in records if item["status"] != "complete"]
    require(not failures, "Native campaigns incomplete; preserved evidence identifies: " + ", ".join(failures))
    print("WINDOWS_CAMPAIGNS_COMPLETE " + json.dumps({
        "runs": len(records), "candidate_receipts": len(records) * plan["candidate_count"],
        "candidate_receipts_checked": len(records) * plan["candidate_count"],
        "replayed_recipe_receipts": sum(item["replayed_recipe_receipts"] for item in records),
        "mutation_rejection_receipts": sum(item["mutation_rejection_receipts"] for item in records),
        "verified_sampled_candidates": sum(item["verified_sampled_candidates"] for item in records),
        "unrendered_candidate_receipts": sum(item["unrendered_candidate_receipts"] for item in records),
        "native_recorded_pixel_replay_complete": True, "algorithm_source": plan["algorithm_source"],
        "executable_sha256": exe_hash, "output": str(output),
    }, sort_keys=True), flush=True)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, TypeError) as error:
        print("Windows campaign evidence failed: " + str(error), file=sys.stderr)
        raise SystemExit(2)
