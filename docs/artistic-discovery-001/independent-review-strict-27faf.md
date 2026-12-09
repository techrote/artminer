# Independent strict-profile discovery review

**Disposition: Experimental / Draft / HOLD. No owner artistic admission.**

The corrected arithmetic profile produces the same discovery archives on native Windows and the Linux research host. All **36 manifests, 36 complete checkpoints and 36 candidate receipt files are byte-identical**. Each platform generated 3,456 sampled frames, and the independent Windows replay job verified all 3,456 samples from the Linux cohort. The archive search increases descriptor coverage in this declared comparison, while retaining adverse findings: fewer globally distinct sampled pixel identities, slightly more near duplicates, a missed rare baseline region and visually redundant branching families.

This review concerns exact source `27faf442ddb81ef51cceae6f77c2a4792235e76d` and [CI run 48198982624](https://github.com/techrote/artminer/actions/runs/48198982624). The [Windows audit](review-strict-27faf/windows.json), [Linux audit](review-strict-27faf/linux.json), [complete file comparison](review-strict-27faf/cross-platform.json), [native arithmetic proof](review-strict-27faf/arithmetic.json) and [baseline artwork availability proof](review-strict-27faf/baseline-availability.json) contain the underlying measurements and identities. Historical c435/825799 reports remain separately labelled evidence from the prior floating-point profile.

## Source and arithmetic qualification

The algorithm identity is `dc1b67f7cb581567a6d64b06d7a5173cad3d527827795bf57db311e5cbe1d197`, comprising unchanged algorithm code identity `b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87` and the explicit `separate-multiply-add-v1` policy. The non-MSVC canonical build disables multiply-add contraction. Existing MSVC `/fp:precise`, operator versions, mutation arithmetic source and accepted Windows golden expectations remain unchanged. Earlier Linux archives reject under the new source identity; no source override, checkpoint normalization or replacement of historic expected pixels was used.

The motivating mutation-v1 case is retained exactly: parent `9bd3a72c22adcd0da1921106a0b169d8`, operation seed `17452683708703465810`, strength 0.18, node `source`, parameter `offset_x`. Separate arithmetic yields the accepted value **101051.739491523**. Historical Linux contraction yielded **101051.739491522** at this rounding boundary. The old Linux executable contained a fused multiply-add instruction in parameter mutation; that finding and the scalar reproduction remain in [the diagnostic](mutation-portability-diagnostic.md).

Both strict executables now produce the exact accepted value and child recipe identity **176a28dc6e3e2307a922af758a1dd186**. The arithmetic artifacts contain five identical files: the case, parent recipe, child recipe, ordered lineage and observation JSON. Their SHA256 values and complete small text outputs are preserved in the arithmetic proof. The original scalar fixture did not assume a newly selected whole-child fingerprint; the fingerprint above is an observed result from both platforms.

The byte comparison extends to complete archive state, including ordered lineage, mutation receipts, descriptors, elite membership, original recipe identities, sampled render identities and rejection accounting. This is stronger than comparing a gallery or aggregate statistics. It establishes equivalence for the declared campaigns and arithmetic case; it does not prove that every possible graph, compiler or future platform has identical floating-point behavior.

## Declared comparison and independent audit

The frozen plan uses six distinct founders—architectural-recursion, dendritic-estuary, woven-currents, excitable-islands, living-vaults and underground-atlas—and three seeds: 20261208, 1031 and 7717. Each strategy receives 96 candidates per run, including the original founder control, at 96 by 96 pixels, with two workers, fixed 16-candidate generations, parameter mutation radius 0.18 and the same explicit observation schedule. The two archive axes are hierarchy and anisotropy, each split into eight fixed bins. Contrast and coherence are separate Pareto objectives, with up to three elites per bin.

The comparison strategy is the actual AM-010 Quarry candidate derivation, with the same founder and parameter strength, rather than a new unrelated random sampler. All 18 pairs have equal candidate and sampled-frame budgets. Actual compute time is measured and differs between strategies; an equal render budget is not an exactly equal compute budget.

The independent audit validates the full declared matrix, source/catalog identities, manifest and checkpoint checksums, receipt ordering, TSV joins, configuration equality, render-attempt accounting and canonical summary reconciliation. It recomputes descriptor coverage, duplicates and distances from raw candidate receipts. The full audit read bounded ZIP members over HTTP Range, checking size and CRC before parsing. It read 3,822,911 bytes from the native artifact and 4,760,254 bytes from the Linux artifact, with 186 requests per artifact; it did not extract the image galleries or generate new candidates. The separate two-work baseline availability check read another 449,553 and 1,421,885 bytes respectively.

The raw artifacts are **16235172242**, `ArtMiner-discovery-native-Windows-campaigns`, and **16233989761**, `ArtMiner-discovery-matched-campaigns`. Both contain all 36 complete runs. The ordinary independent metrics helper can reproduce the audit from extracted artifacts; the checkpoint comparison helper independently compares the two artifact trees. The report records the exact metric-helper digest and plan identity.

## Search gains and adverse findings

Canonical metrics are identical on the two platforms.

| Metric over 18 campaigns per strategy | Archive search | AM-010 Quarry |
| --- | ---: | ---: |
| Sampled frames / rendered candidates | 1,728 | 1,728 |
| Mutation rejections / render rejections | 0 / 0 | 0 / 0 |
| Mean occupied bins per campaign | 8.8333 | 6.7222 |
| Union of occupied bins | 29 of 64 | 18 of 64 |
| Globally unique sampled pixel identities | 1,687 | 1,695 |
| Sum of per-campaign unique pixel counts | 1,708 | 1,709 |
| Near-duplicate receipts | 27 | 24 |
| Near-duplicate rate | 1.5625% | 1.3889% |
| Mean per-campaign pairwise descriptor distance | 0.219514 | 0.182907 |
| Median per-campaign nearest descriptor distance | 0.060509 | 0.053597 |

Descriptor distances use eligible candidates after the recorded near-duplicate exclusion, not only surviving elites. Global unique-pixel counts include founder controls, so they should not be mistaken for a number of distinct artworks. Exact identity and near-duplicate screening answer different questions.

Archive coverage wins in **14** paired runs, ties in **3** and loses in **1**, with a median gain of two bins. The loss is underground-atlas, seed 7717, by one bin. The ties are architectural-recursion at seeds 7717 and 20261208, and woven-currents at seed 7717. Both measured descriptor distances improve in all 18 pairs. The small fixed cohort does not establish a universal search ranking.

| Seed, pooled over six founders | Mean bins: archive / Quarry | Union bins: archive / Quarry | Unique pixels: archive / Quarry | Near-duplicate rate: archive / Quarry |
| --- | ---: | ---: | ---: | ---: |
| 1031 | 9.8333 / 6.6667 | 24 / 15 | 568 / 571 | 2.0833% / 1.3889% |
| 7717 | 8.1667 / 7.1667 | 18 / 16 | 569 / 568 | 1.5625% / 1.3889% |
| 20261208 | 8.5000 / 6.3333 | 18 / 15 | 570 / 570 | 1.0417% / 1.3889% |

The gain in occupied descriptor regions therefore appears across all three seeds. It does not accompany a gain in global exact pixel count, and it does not eliminate repetition. Parameter exploration of the dendritic founder continues to produce many related rooted-tree forms, despite distinct canonical pixels. That family needed strict visual curation rather than a larger gallery count.

Rarity is a descriptive comparison against the pooled baseline, with “observed rare” defined as at most 1% of its eligible receipts. The archive reaches **12 cells never visited by this baseline cohort**, containing 13 candidates in total. Only cell (1,3) is reached in two archive runs; every other baseline-unseen cell occurs in one run. Those thinly sampled regions are promising leads, not a robust rare-discovery guarantee.

The archive reaches **8 of the 9 baseline-observed rare cells**, missing (0,4), which has one baseline candidate. It also has fewer candidates in rare cells (1,2), (3,2) and (4,1). Baseline-unseen and baseline-observed rarity remain separate in the JSON, and there is no significance or aesthetic-quality claim attached to either.

## Native CPU, elapsed time and memory

These totals cover fresh, complete generation invocations only. Every native timing record has `complete_campaign_timing=true`; resumed invocations cannot silently enter the matched timing totals.

| Platform and strategy | Sum of wall time | Sum of process CPU time | Largest recorded process memory observation |
| --- | ---: | ---: | ---: |
| Native Windows archive | 31.9069 s | 59.1094 s | 12,640 KiB peak working set |
| Native Windows Quarry | 34.0311 s | 62.6094 s | 12,652 KiB peak working set |
| Linux research archive | 13.3030 s | 24.6058 s | 34,628 KiB `ru_maxrss` |
| Linux research Quarry | 14.6860 s | 27.2639 s | 34,628 KiB `ru_maxrss` |

Native Windows used MSVC 19.52.37029.0 on a four-CPU Windows Server 2025 runner. Process CPU comes from `GetProcessTimes` on the retained child process handle, summing user and kernel time across its threads. CPU granularity is visible in the measurements; the decimal formatting does not imply finer timer resolution. It excludes the Python observer and any descendants.

The native compatibility field named `peak_rss_kib` is **Windows PeakWorkingSetSize divided by 1024**, obtained through `GetProcessMemoryInfo`. It is not Unix RSS, private allocation size or an enforced memory ceiling. The observer sampled immediately, at requested 5 ms intervals and after exit; every campaign has at least 94 successful memory queries, no recorded query errors, and the largest observed scheduling gap was 6.957 ms. A later peak could be missed if a final memory query failed. Working set includes resident shared or mapped pages.

Linux uses child `os.wait4` CPU accounting and `ru_maxrss`. Its compiler, operating system, executable and host differ. The rows are separate host measurements, not a Windows-versus-Linux efficiency comparison. Wall time includes process startup and pipe draining; the native observer adds host work. Neither table measures physical GPU throughput or interactive UI responsiveness.

The archive consumes less CPU in this run matrix, but search changes which recipes are evaluated, and evaluation cost varies with their parameters. The result is a measured cost of this cohort, not a general claim that archive management itself accelerates rendering.

## Actual reviewed works and availability bounds

The archive and the baseline both contributed works retained after actual alpha-correct full-resolution review. The following bounds connect a reviewed recipe to its exact receipt in the strict campaign. Archive entries match both the original recipe identity and the recorded search-sample identity. Baseline entries match their exact original recipe identities and record the strict sample identities separately.

| Reviewed work or development parent | Campaign candidate | Windows receipt observed by | Linux receipt observed by |
| --- | --- | ---: | ---: |
| Littoral Membranes, parent of the 256-lattice development | excitable-islands / 1031 / archive / 92 | 2.9493 s | 0.9284 s |
| Pelagic Walls | excitable-islands / 20261208 / archive / 52 | 3.5748 s | 0.6869 s |
| Perforated Transit | living-vaults / 20261208 / archive / 48 | 2.6592 s | 0.4195 s |
| Diagonal Reliquary, parent of the 256-lattice development | living-vaults / 20261208 / archive / 29 | 2.6592 s | 0.2816 s |
| Branch Grammar | dendritic-estuary / 7717 / archive / 95 | 0.5138 s | 0.3472 s |
| Open Lattice Bridge | woven-currents / 1031 / Quarry / 49 | 3.2171 s | 1.2962 s |
| Dark Chamber Assembly | woven-currents / 7717 / Quarry / 68 | 3.1139 s | 1.5391 s |

These are retrospective bounds from epoch publication observed through the process pipe, **not timed human decisions or an unbiased time-to-beauty benchmark**. Native CRT buffering can delay many progress lines until near completion, so the Windows bounds are especially loose. The selected indices were not a predeclared stopping rule. They cannot establish that one strategy reaches interesting art sooner.

Littoral Membranes and Diagonal Reliquary were explicitly developed by changing lattice size from 128 to 256 at 512-pixel output. Their original parents, parameter-change receipts and child recipes remain distinct. That intervention improved edge definition but also altered morphology; the developed works are not relabelled unchanged search outputs. The table times their searched parents, excluding later manual development and full-resolution renders. Historical render-duration fields retained in the selection ledgers are not strict-profile timings.

The generic Root Compass study remains a reviewed rejection. Tight topology locks produced 37 rejected topology operations in the earlier constrained follow-up, with no accepted topology change; that adverse evidence remains separate from the later successful type-safe routing probe. Local structural locks preserve the specified node and wiring boundaries, not guaranteed dominance over the final output. A routing bypass can satisfy a local lock while removing the visual trait, which is why independent visual review remains necessary.

## Acceptance boundary

All six jobs for the audited source passed: native Debug, native Release/package qualification, research core, native campaign generation, independent Windows campaign replay and independent Windows art replay. The art replay gate reports 90 verified observations—29 selected still works, eight larger still editions and 53 temporal frames—and the native studio specialist independently compared all IDs, ticks, dimensions and raw hashes against the Linux gallery receipts. These observations support source-matched reproduction; the separate gallery ledger governs selection and work counts.

This report establishes reproducible bounded search, a corrected explicit arithmetic contract, measured descriptor exploration and honest curation evidence. It does not claim owner artistic admission, physical GPU qualification, comprehensive out-of-memory survival or a long-duration owner workflow session. The original application and prior recipe contracts remain separate from the new archive format. Experimental / Draft / HOLD remains the delivery status.
