# ArtMiner 1.0 release readiness

This document is the release record for AM-015. It distinguishes deterministic/correctness contracts from performance observations and hardware-dependent UI goals.

## Release identity

The product release is `ArtMiner 1.0.0`, channel `stable`. `ArtMiner --version` prints the product version plus the recipe, evaluator, exporter, mutation and Quarry semantic-version matrix. GUI browser and lineage titles also display `1.0.0`.

The recipe schema and canonical evaluator remain version 1. The v1 release does **not** change canonical rendering semantics established by earlier milestones; AM-015 hardens boundaries, persistence and packaging around those semantics.

## Portable package

`scripts/0Package.cmd` is the authoritative packaging path. From a Release build it creates a clean `dist/ArtMiner-1.0.0-win-x64/` directory and a matching ZIP. The staged package contains the native `ArtMiner.exe`, project documentation, example recipes and portable workspace directories. It deliberately does not copy compiler outputs, caches or developer debris.

The release uses the static MSVC runtime (`/MT` in Release), Windows system APIs/libraries already required by ArtMiner, and no third-party runtime or installer. Package creation smoke-tests the exact staged executable with:

- `ArtMiner --version`
- portable workspace creation/check
- recipe validation
- a canonical headless PNG render

GitHub Actions builds/tests Release, runs the representative benchmark, runs the packaging/smoke script, and publishes the ZIP as a workflow artifact.

## Local input and resource limits

Local recipe text is treated as untrusted input. File-backed recipe loading is bounded before allocation and canonical parsing enforces the same contract for in-memory callers.

| Boundary | v1 limit / behaviour |
| --- | --- |
| Recipe file/source | 8 MiB maximum |
| Single recipe source line | 64 KiB maximum |
| Encoding | strict UTF-8; malformed UTF-8 and raw NUL rejected |
| Nodes | 4,096 |
| Parameters | 65,536 total |
| Edges | 16,384 |
| Outputs | 1,024 |
| Metadata records | 4,096 |
| Render dimension | 1..16,384 each, additionally checked for byte-count overflow |
| Persisted favourites | 4,096 entries |
| Persisted lineage records/specimens | 4,096 entries per lineage directory |
| Export frame count | 256 |
| Quarry candidates | existing manifest limit of 1,000,000 |
| Quarry workers | existing scheduler limit of 64 |
| Quarry render dimension | existing manifest limit of 4,096 |

Recipe, export and topology/evaluator allocation math continues to use checked byte/count helpers where dimensions can multiply. Programmatically constructed oversized recipes are rejected by `validate_recipe` before graph maps/adjacency structures are allocated.

AM-015 also tightened the contract boundary between validation and execution for dependent parameters. `core.scalar.quantize` now rejects `maximum <= minimum` during normal recipe validation rather than accepting the recipe and failing only when the evaluator runs. The final benchmark exposed this gap because independent parameter mutation could place two individually in-domain values into an illegal relationship. Parameter-mutation operator version 1 now keeps its original attempt as attempt zero, then uses at most 31 additional deterministically derived attempts only when normal recipe validation rejects the candidate. Existing successful v1 mutation identities therefore remain unchanged; seeds that previously produced no valid child now follow a bounded, reproducible recovery path rather than failing later during thumbnail or Quarry evaluation.

Export filename stems are a restricted portable token and reject path separators, `.`/`..`, absolute/path-like content and traversal. Export sets are created transactionally in same-parent staging and published only after completion. Existing destinations are never silently overwritten.

Quarry manifests/checkpoints/caches keep their earlier bounded-read, identity and checksum contracts. Cache corruption is disposable and never authoritative. Checkpoint/resume failures are explicit; a malformed or mismatched checkpoint is not silently interpreted as another job.

## Recovery and authoritative state

The portable workspace remains authoritative. Caches remain disposable derived data.

The specimen browser now atomically writes `recipes/recovery/current.amr` whenever the selected authoritative recipe changes. On launch without an explicit `--open`, startup order is:

1. a valid recovery snapshot;
2. a persisted favourite;
3. an empty browser.

An explicit `--open` always wins. Recovery is validated as a bounded UTF-8 recipe and must pass normal graph validation. Corrupt recovery is reported and ignored rather than guessed or repaired semantically. The next valid selection can atomically replace it.

Favourites and lineage records/specimens use same-volume temporary files and `MoveFileExW(..., MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` for durable replacement. Lineage filenames remain fingerprint-bound. Missing ancestry snapshots continue to degrade provenance browsing without changing the valid child recipe.

Quarry cancellation remains at deterministic batch boundaries and resume revalidates manifest/checkpoint identity and contiguous result state. Export interruption cannot publish a partial export as completed output.

## Shutdown and device-loss audit

AM-015 reviewed the UI/model boundaries rather than adding new semantic state to rendering code. The preview remains derived from immutable recipe snapshots. Thumbnail work remains bounded by the fixed worker pool; specimen ordering is independent of completion order. Browser shutdown now joins the pool and drains any already-posted thumbnail completion objects before process exit.

The D3D11 preview remains noncanonical and already supports device recreation/fallback. Present/recovery errors are surfaced in the status line; the canonical CPU evaluator is still the reference result. Playback and Quarry workers retain their existing explicit stop/cancellation ownership and regression coverage.

## Performance methodology

`ArtMinerReleaseBenchmark.exe` is a repeatable throughput characterization, not a deterministic timing test. It reports wall-clock milliseconds for:

- canonical static reference preview;
- a deterministic 16-specimen 96×96 mutation grid render;
- representative reaction-diffusion growth rendering;
- representative particle/feedback rendering at tick 12;
- transactional PNG export;
- eight 96×96 Quarry candidate evaluations.

CI executes the benchmark after all tests. Timings vary with runner load, CPU generation, storage and security software, so they are observations rather than pass/fail thresholds.

### Accepted AM-015 CI measurements

The accepted implementation-head measurements came from GitHub Actions run `35089439612` on 2026-09-16, using the hosted `windows-2025-vs2026` image version `20260907.229.1` (Windows Server 2025, build 26100), x64 Release. They characterize hosted-runner CPU/storage throughput only and are not physical-GPU qualification data.

| Workload | Observed wall-clock |
| --- | ---: |
| canonical static reference preview | 39.1746 ms |
| deterministic 16×96×96 mutation grid | 91.6799 ms |
| reaction-diffusion reference render | 415.317 ms |
| particle/feedback tick 12 | 1.3884 ms |
| transactional PNG export | 50.8892 ms |
| Quarry 8×96×96 candidates | 78.4 ms |

The benchmark evidence artifact was published by that run as `ArtMiner-1.0.0-release-benchmark`. The same run successfully staged, smoke-tested and published `ArtMiner-1.0.0-win-x64.zip`; the uploaded workflow artifact ZIP had SHA-256 `0aaf828db2a450fe254cff5bd7f783eb21128117aae8315229cd00faf5af4494`.

## 60 Hz UI responsiveness target

The 60 Hz target applies to interactive UI/preview responsiveness where hardware permits; it is not a promise that canonical CPU evaluation of every recipe completes in 16.67 ms. The browser keeps preview presentation on the UI timer while mutation thumbnails render in a bounded background pool. The status line exposes preview path, presented frame count and last-present milliseconds so a physical Windows system can distinguish GPU presentation latency from canonical CPU generation throughput.

GitHub-hosted Windows CI is useful for correctness and CPU throughput but is not a representative physical-GPU qualification environment. The release therefore does not claim a hardware-specific 60 Hz qualification from CI alone. Follow-up issue #32 records the required named-hardware characterization without weakening canonical semantics or conflating presentation with evaluation throughput.

## Release audit disposition

AM-015 audited the requested release surfaces with these dispositions:

| Surface | Disposition |
| --- | --- |
| Recipe parsing / evaluator dispatch | Hardened source/structure limits; unsupported versions remain explicit errors; dependent quantize legality is now rejected by the public validator before evaluator dispatch; canonical valid-recipe rendering semantics are unchanged. |
| Specimen / Quarry parameter mutation | Validator-gated, bounded deterministic retry prevents independently mutated dependent parameters from surviving as execution-invalid children. Attempt zero preserves every previously successful v1 child identity. |
| UI/model separation | Recipe remains authoritative; preview/thumbnails derived; recovery contains canonical recipe only. |
| Stateful replay | Existing fixed-tick reset/replay/cache-disposal regressions retained. |
| Quarry resume/cache | Existing checksummed bounded checkpoint/cache contracts retained; cache non-authoritative. |
| Export/provenance | Existing transactional/checksummed provenance retained; traversal regression added. |
| Glyph/ANSI and material workflows | Their recipe CLI loaders now use the common bounded UTF-8 path; existing exact-byte/material tests retained. |
| Topology mutation | Existing deterministic typed limits/locks/provenance tests retained; recipe validator now also supplies outer structural bounds. |
| Persistence/recovery | Atomic favourites/lineage retained and session recovery added. |
| Shutdown/device loss | Thumbnail shutdown leak window closed; D3D loss/fallback remains explicit and noncanonical. |
| Packaging/versioning | 1.0.0 metadata, clean portable package, staged smoke tests and CI artifact added. |

No known release-blocking defect from this audit is intentionally left undocumented. The repository still has an unresolved project-licence decision; AM-015 does not invent or silently choose a licence.

## Verification

Release acceptance requires the strict Windows `/W4 /WX` build and complete CTest suite to pass on the final PR head, followed by successful benchmark and package smoke steps. The accepted implementation-head run passed all 28 CTest checks, the benchmark, staged portable smoke tests and both artifact-upload steps. The final documentation-only head is required to repeat that complete CI path before merge.

AM-015 regression coverage includes malformed UTF-8, raw NUL, oversized source/files, direct parser resource-limit classification, programmatic graph limits, recovery round-trip/corruption handling, export traversal rejection, and deterministic validation-safe mutation across dependent quantize parameters. The staged package smoke path verifies `--version`, workspace creation, recipe validation and a canonical headless PNG render using the exact packaged executable before archiving.

## Experimental Discovery 001 branch

The AM-015 record above remains the historical stable-release qualification.
This experimental branch identifies itself as **Experimental / Draft / HOLD**
and packages ArtMiner-Discovery-001-win-x64.zip. It does not merge, rename or
silently replace the accepted release.

The [Discovery results](artistic-discovery-001/RESULTS.md) and
[qualification record](artistic-discovery-001/QUALIFICATION.md) document the new
operators, bounded search, native studio, arithmetic-policy correction, matched
campaigns, actual artwork and remaining artistic/hardware gates. Existing
Windows goldens and version 1 recipes remain authoritative. The delivered
SOURCE.txt records the exact package commit, code identity, declared floating
contract and compiler.

Final qualification includes both Windows configurations, actual extracted
portable startup, independently generated platform cohorts, cross-platform
checkpoint/sample replay and exact native RGBA/PNG artwork export. Physical GPU
presentation, a multi-hour owner authoring session and owner artistic admission
remain unqualified; the draft must not be described as an admitted release.
