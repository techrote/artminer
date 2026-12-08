# Independent review of the first frozen discovery cohort

Archive search broadened descriptor coverage in this declared experiment, while several adverse findings constrain that result. This is an independent receipt audit and agent visual review, with all artwork remaining Experimental / Draft / HOLD.

## Source and comparison

The evidence is GitHub Actions run [48188677899](https://github.com/techrote/artminer/actions/runs/48188677899), commit c435bab8e46ec44c62cde437c036ff46d69576ce, matched-campaign artifact [16231835316](https://github.com/techrote/artminer/actions/runs/48188677899/artifacts/16231835316). Its frozen canonical algorithm source is b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87.

The predeclared matrix contains six founders, three seeds and two strategies: thirty-six runs and eighteen matched pairs. Every run has 96 observations at 96 by 96 pixels with two workers, including one shared founder control and 95 mutations. Families are parameters only. The archive uses adaptive radius and archive-parent selection; baseline derivation calls accepted AM-010 Quarry with the same base radius and seed. Both use the same eight-by-eight hierarchy/anisotropy grid, objectives, deduplication thresholds and three elite slots per cell.

The independent script validated all 36 manifests, checkpoints, raw TSV receipts and timing records, including source identity, checksums, dimensions, original founder recipe content, per-candidate joins and independently calculated summary counters. All 18 pairs matched. Native replay of recipes and canonical pixels remains a separate qualification gate.

## Aggregate observations

| Measurement | Archive | Quarry baseline |
|---|---:|---:|
| Search frame invocations | 1,728 | 1,728 |
| Complete sampled candidates | 1,728 | 1,728 |
| Mutation/render-rejected candidates | 0 | 0 |
| Mean occupied cells per run, out of 64 | 8.833 | 6.722 |
| Occupied-cell union across the whole strategy | 29 | 18 |
| Global unique sampled pixel identities | 1,687 | 1,695 |
| Near-duplicate rejections | 27 | 24 |
| Near-duplicate rate among complete samples | 1.5625% | 1.3889% |
| Mean pairwise descriptor distance, averaged over runs | 0.219565 | 0.182907 |
| Median of run median nearest-neighbour distances | 0.060509 | 0.053597 |
| Sum of measured search process wall time | 14.398 s | 15.563 s |
| Sum of measured search process CPU time | 26.676 s | 28.819 s |
| Maximum observed search process RSS | 34,608 KiB | 34,608 KiB |

Archive occupancy improved in fourteen pairs, tied in three and decreased in one. The median paired difference was two cells. Mean pairwise and median nearest-neighbour descriptor distances increased in all eighteen pairs. These are measurements in the declared descriptor space, not estimates of artistic worth.

Timing records cover the search subprocesses. Presentation, full-output rendering, replay, extraction and subsequent development are excluded. No repeated timing protocol or physical GPU measurement is claimed. Different evolved parameters can alter canonical rendering cost, so the lower measured archive cost is an observation from this cohort rather than proof of lower algorithmic overhead.

The separately recorded descriptor microbenchmark used six actual 96-pixel founder images with 64 extraction repetitions each. Median extraction time ranged from 0.172842 to 0.180246 milliseconds; mean time ranged from 0.175758 to 0.186896 milliseconds. Raw measurements are in the artifact's measurements/descriptor-cost.txt.

## Seed sensitivity and adverse findings

| Seed | Archive mean occupied cells | Baseline mean occupied cells | Archive/baseline pixel identities across the six founders |
|---:|---:|---:|---:|
| 1,031 | 9.833 | 6.667 | 568 / 571 |
| 7,717 | 8.167 | 7.167 | 569 / 568 |
| 20,261,208 | 8.500 | 6.333 | 570 / 570 |

The underground-atlas comparison at seed 7,717 lost one occupied cell. The architectural-recursion comparisons at seeds 7,717 and 20,261,208 and woven-currents at 7,717 tied in coverage.

Archive search produced three more near-duplicate rejections and eight fewer globally unique sampled pixel identities than baseline. Broader descriptor coverage therefore did not mean a larger set of unique images.

Using the predeclared descriptive one-percent baseline-frequency threshold, archive search reached twelve cells unseen by baseline. Most of these new cells occurred only once; only cell (1,3) was reached by two separate archive runs. The result warrants development and replication, not a claim of reliable access to every rare region. Archive search entirely missed baseline's observed-rare cell (0,4), and reached cells (1,2) and (4,1) less often.

Visual review found substantial redundancy in the parameter-only dendritic campaigns: many candidates retained the same rooted-tree silhouette. Only two contrasting network compositions were shortlisted. Lattice campaigns also filled descriptor regions with nearly flat fields, isolated disks and thresholded noise. Those are useful search failures to retain, but they do not justify gallery entries.

## Full-output curation and two explicit development branches

Fourteen suggested lattice/network candidates were replayed and rendered at their original 512 by 512 output. Raw RGBA, exact render stdout identities, recipes and ancestry were preserved. Display PNGs compose the RGBA over black using the stored alpha; no contrast, colour or sharpening operation was applied.

Full-size review rejected eight candidates. Several small previews concealed weak soft boundaries, low contrast or insufficient structural presence. The compact search-selection-c435.json records both the six-work shortlist and the explicit rejections, with recipes and receipt identities embedded.

| Number | Suggested title | Search parent | Selected form |
|---:|---|---|---|
| 1 | Littoral Membranes | excitable-islands, seed 1,031, candidate 92 | Explicit lattice-size 256 development |
| 2 | Pelagic Walls | excitable-islands, seed 20,261,208, candidate 52 | Unaltered candidate |
| 3 | Perforated Transit | living-vaults, seed 20,261,208, candidate 48 | Unaltered candidate |
| 4 | Diagonal Reliquary | living-vaults, seed 20,261,208, candidate 29 | Explicit lattice-size 256 development |
| 5 | Branch Grammar | dendritic-estuary, seed 7,717, candidate 95 | Unaltered candidate |
| 6 | Root Compass | dendritic-estuary, seed 1,031, candidate 95 | Unaltered candidate; sparse-composition review point |

The two development branches change only the semantic parameter membrane/lattice_size from integer 128 to 256. Render dimensions remain 512 by 512. Each retains its original parent recipe and a precise parameter-change receipt. Stale stochastic mutation annotations were removed from the child and replaced by explicit development provenance.

Increasing lattice size changed morphology as well as edge fidelity. Littoral Membranes develops clearer closed boundaries and merged capsules; Diagonal Reliquary resolves smaller internal recursive chambers. They are distinct recipes with new canonical pixel identities, not upscaled or relabelled original candidates.

The developed recipe identities are c18d0390e4e68be1d83e931e54e7bb90 and 9047416363c3436a8fcff237493fc3fb; their respective canonical pixel identities are da5535699c90aa49 and 6c9a304de3a46265. The native research renderer was Git commit 63695a874ed6b6c926d0f4d11e32edde6cb4d9a5 with the same frozen algorithm source. Its executable SHA-256 was 304f1adce0e6994beeeeffcd8f6ded7ba049b9c4c89dab98807ac307453fd541.

The six-work list is agent curation, not owner artistic admission. The sparse second network and the lower-contrast architectural work remain explicit review points. The selection does not inflate its count with the rejected sibling variants or with both parent and developed child.

## Reproduction and limits

Use scripts/review_discovery_campaigns.py against the extracted campaigns directory. The adjacent metrics-method.md explains denominators, source checks and timing limits. The review CSV files preserve every matched pair and every observed cell; aggregate.json stores the strategy-level arithmetic.

The optional search-visual-review-c435.tsv ledger records retrospective candidate judgments. Its earliest-interesting timing can only be reported as the observed epoch by which the original candidate receipt was available. That time does not include later human/agent review or the two development branches, and it is not exact per-candidate rendering completion.

The cohort isolates a parameter-only search intervention over six new founder systems. It does not benchmark topology mutation, crossover, long temporal archives, UI responsiveness or every possible operator combination. The passing tests and separate artistic follow-up evidence cover different questions and should retain their own labels.
