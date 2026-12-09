# Independent campaign metrics method

The developer helper scripts/review_discovery_campaigns.py audits the frozen campaign output without importing ArtMiner libraries or changing canonical algorithms. It requires Python 3.10 or newer and only the standard library. Python is not a product runtime dependency.

## Run the review

Run the matched campaign helper first, then:

    python3 scripts/review_discovery_campaigns.py path/to/campaign-output path/to/new-review-output

The input directory contains plan.json, runs.json and the declared campaign subdirectories. Paths remain usable after artifact extraction: the review resolves each campaign ID below the supplied root before considering the original absolute directory recorded by the runner. Existing review output is refused.

The script expands every founder, seed and strategy in the frozen plan, so missing or failed runs remain visible. Failure returns exit code 2 after writing the incomplete evidence report. The optional --allow-incomplete switch changes that exit status only; it does not mark a missing run complete or include it in a complete matched pair.

Outputs are metrics.json, runs.csv, pairs.csv, seed-summaries.csv, bins.csv and REVIEW.md. Compact DISCOVERY_METRICS_SEED and DISCOVERY_METRICS_PAIR JSON lines are also printed for inspection in CI logs.

## Independent checks

The parser implements the actual C++ std::quoted receipt grammar, including multiline embedded recipes. It checks the manifest and checkpoint FNV checksums, manifest/source identity, complete epoch boundaries, contiguous candidate indices, ordered parent receipts, descriptor order/ranges and independently calculated bin coordinates.

It joins every TSV row to the checkpoint, checking original recipe identity, sampled render identity, full sampled pixel identity, operation/seed/radius, ordered parent identities, descriptors, duplicate links and admission disposition. It independently recomputes render-attempt totals, unique pixel identities, duplicate counts, initial admissions, rejection counts and archive occupancy, then checks the native run summary.

Each run is checked against the predeclared source, seed, sample size, candidate count, generation size, base radius, exploration, mutation families, axes, objectives and elite capacity. Unplanned locks, restrictions and constraints are rejected. Each completed archive/baseline pair must also share catalogue identity, explicit sample ticks, complete founder recipe source, duplicate thresholds and all archive measurement settings.

These are independent receipt and arithmetic checks. The native discovery replay command remains the separate authority for graph validity, operation replay and independently rendered canonical pixels.

## Metrics and denominators

Coverage is the number of occupied archive cells divided by the fixed configured cell count. Visited cells include eligible rendered candidates even when local Pareto competition rejected them. Initial admissions are historical events, so they are reported separately from the final elite count in the native summary.

Unique-pixel counts use the complete sampled pixel identity, which includes every explicit frame. Exact pixel repeats and near-duplicate rejections are distinct measurements. The near-duplicate rate uses completed rendered candidates as its denominator. Novel mutation pixels exclude the shared founder-control identities.

Descriptor diversity is measured among eligible candidates that survived duplicate rejection, using the RMS distance over the sixteen fixed descriptors. Orientation uses circular distance. The report supplies mean pairwise distance and median nearest-neighbour distance. These measurements describe this descriptor space; they are not artistic quality scores.

Per-seed summaries keep the two strategies separate, reporting mean per-run coverage, union coverage across founders, unique sampled identities, duplicate rates, actual frame attempts, summed CPU/wall time and maximum observed process RSS. Paired deltas always mean archive minus actual AM-010 Quarry baseline.

A render attempt is an invocation of the canonical renderer for one sampled frame. Attempts belonging to an unsuccessful candidate can include successful early frames or a subsequent descriptor failure. The report therefore names them attempts_on_unsuccessful_candidates rather than claiming every one was a failed renderer call.

## Rare regions and time bounds

The default rarity threshold is declared as one percent before reading campaign outcomes. A baseline-rare-observed cell has positive pooled baseline frequency no greater than that threshold. A baseline-unseen cell has zero baseline observations. The categories remain separate. Frequency uses baseline candidates within the configured axes and constraints, including duplicates; it is not calculated from a selected gallery.

This is a descriptive retrospective analysis of the predeclared cohort. It does not establish a prospective novelty target or artistic success. Rarity is reported both as candidate visits and as the number of independent campaign runs reaching a cell.

The runner records monotonic elapsed times when complete epoch progress lines are observed. For a candidate, the review can report the first epoch receipt observed after its index. This is an availability upper bound. It is not the exact rendering completion time or the time a person made a judgment.

An optional visual-review TSV can be supplied with --reviews. Its columns are run_id, index, decision and note. Decision must be selected, interesting or rejected. All decisions are retained; the report can identify the earliest visually interesting index and the observed epoch time by which its receipt was available. A ledger recorded after viewing contact sheets is explicitly retrospective. No unattended numeric threshold is labelled an artistic judgment.

## Compute and measurement limits

Whole-process wall time, user/system CPU time and peak RSS come from each runner run.timing.json record. Search timings exclude the separately measured presentation, export and replay processes. These are host canonical CPU measurements, with no claim about physical GPU speed or interactive frame rate.

Candidate-budget equality does not guarantee equal render attempts, successful samples or CPU time. Each matched pair explicitly reports the first two equalities and the measured cost deltas. Descriptor extraction time is not inferred from total runtime; separately measured descriptor-benchmark results belong in the campaign report.

Source-preserving UI, documentation or analysis changes do not invalidate an archive. The manifest algorithm identity hashes core, node and Quarry source contents; exact executable Git identity remains a separate package qualification record.

## Qualification of this helper

The helper was executed against two real five-candidate campaigns, one archive and one accepted Quarry baseline, using the CI-built research executable from commit 63695a874ed6b6c926d0f4d11e32edde6cb4d9a5, artifact 16228384902. Both runs used the architectural-recursion founder, seed 123, 24-pixel samples, generation size 2 and base radius 0.18. It validated both complete receipts and their matched pair.

Four copied-input adverse cases were also executed: a missing planned run, a TSV pixel-identity mismatch, a corrupted checkpoint checksum and a changed algorithm source. Each returned exit code 2 and retained explicit failed-or-missing entries. These tiny cases qualify the analysis helper and are excluded from the predeclared thirty-six-run artistic comparison.

The measured artistic conclusions must come from the complete fixed campaign cohort and actual visual review. Passing this helper does not grant owner artistic admission.

## Native Windows measurement compatibility

The native Windows campaign runner records user/kernel CPU from GetProcessTimes on the retained launched-process handle. Its peak_rss_kib compatibility field is the observed native PeakWorkingSetSize divided by 1024; this is a Windows working-set high-water measurement and must retain its platform/method label when compared with Linux ru_maxrss evidence. Numeric field names remain compatible with this audit; they do not assert identical operating-system memory definitions.

A timing record with complete_campaign_timing=false is rejected by the matched audit. Such a record measures only a resumed invocation, not the complete campaign's compute budget. Its receipts and checkpoint can still be valid; incomplete compute measurements must remain outside matched timing comparisons until the full attempt history is accounted for. Historical Linux timing records omit the marker and retain their existing full-invocation interpretation. Native stdout event times are pipe observations and may be delayed by CRT buffering; they are only upper bounds on availability.
