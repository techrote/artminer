# Autonomous artistic discovery: archive and descriptor contract

**Disposition: Experimental / Draft / HOLD.** This subsystem is a reproducible exploration instrument. Its numerical measurements do not establish artistic worth, and archive admission does not mean owner artistic admission.

## Relationship to accepted Quarry

Discovery adds a separate version-1 manifest and checkpoint format, conventionally named `*.amd`. Existing AM-010 Quarry manifests, enumeration, metrics, caches and accepted recipes retain their original semantics. The new implementation lives above the neutral `artminer_engine` boundary, in `artminer_quarry`, and calls the accepted mutation, breeding, topology, lineage and canonical workflow-render APIs.

The archive is inspired by quality-diversity search. It uses explicit descriptor bins and bounded Pareto sets rather than one population-wide beauty score. The default map has eight hierarchy bins and eight anisotropy bins, with at most two representatives per cell. Artists may use one to three axes, arbitrary fixed subranges within [0,1], up to four representatives per cell and zero to four transparent objectives. The default objectives maximize contrast and flow coherence. Those defaults are exploratory biases, not a universal aesthetic criterion.

## Complete specimen identity

Each candidate receipt contains:

- ordered parent indices and semantic fingerprints;
- operation name, purpose-local seed, operator version through the manifest/ordinary lineage record, and the actual mutation radius;
- the complete editable ordinary .amr recipe at its original dimensions;
- a separate fingerprint for the recipe sampled at the campaign's dimensions;
- a combined fingerprint of all canonical sampled RGBA8 frames in their declared order;
- the complete descriptor vector, 8x8 RGB signature, bin coordinates and admission/rejection reason;
- actual canonical frame invocations, including an attempted frame that fails;
- ordinary parameter/seed/crossover AML or explicit topology lineage where the operation succeeded.

A founder receipt is a rendered control, not a mutation. Failed operations remain raw receipts and do not silently retry as a different operator. A recipe can be opened and rendered without its archive. Discovery metadata is nonsemantic, so provenance does not alter the recipe's canonical pixel meaning. Promoting a specimen must not accidentally replace its full-resolution render settings with thumbnail dimensions.

## Deterministic search order

All founders form the first epoch, in the user-supplied order. Later epochs contain the configured generation size, except the final bounded remainder. The parent frontier is frozen before any work in an epoch starts. Archive changes from candidate i therefore cannot affect another candidate in the same epoch.

Each candidate derives its stream from the manifest root seed, absolute candidate index and fixed discovery domain. Parent selection chooses a founder with the configured exploration probability, otherwise a current elite; elite indices are sorted. Allowed mutation families are canonicalized to parameters, seed, topology, crossover order. Completion order and worker count never select a parent or consume shared randomness.

Adaptive radius uses only the previous completed epoch. Fewer than 15% admissions multiplies the configured radius by 1.5, more than 50% multiplies it by 0.7, otherwise the configured radius is retained. Nonzero adaptive radii are clamped to [0.001,1]. A configured zero radius stays zero. The actual radius is recorded, so this policy is inspectable and replayable.

Topology uses the explicitly expanded operator version 2; ordinary topology APIs keep their accepted version-1 default. Parameter-locked nodes are also structurally protected during topology mutation, so a locked trait cannot disappear through node deletion. Explicit structural locks protect the node's topology. Allowed type-ID prefixes lock disallowed-node parameters and structure, and reject insertions/replacements of disallowed types. Seed variation changes the root seed globally; it is a distinct enabled family, not a promise to preserve every disallowed node's random realization.

Crossover retains ordered A/B identities. Incompatible parents produce a visible rejection receipt. No invalid port connections are guessed.

## Admission, constraints and near duplicates

Candidates are committed in ascending absolute index. First, raw descriptor constraints and axis ranges are applied. The maximum end of an axis belongs to the final bin; the first axis is the fastest varying coordinate, so a 2D index is x + y * x_bins.

Near-duplicate handling is independent of artistic curation. Among earlier eligible representatives, the first exact sampled-pixel identity matches, or the first candidate satisfying both descriptor RMS <= the configured threshold and 8x8 premultiplied RGB mean absolute difference <= the image threshold, becomes the duplicate reference. Orientation uses circular distance. Duplicate receipts and editable recipes are retained. The 8x8 signature is a coarse browsing heuristic; it can miss fine differences, so all sample pixel identities and raw vectors remain available.

Within one cell:

1. An existing representative that is no worse on every enabled objective and strictly better on at least one rejects the new candidate.
2. Otherwise, representatives strictly dominated by the new candidate are removed provisionally.
3. The new candidate joins the nondominated set.
4. If capacity is exceeded, the most crowded candidate is removed. Crowding uses nearest-neighbour distance combining 85% descriptor squared distance and 15% topology squared distance. Equal distances remove the higher absolute index.
5. If the new candidate does not survive thinning, the original cell is retained.

Topology distance is a weighted-multiset Jaccard distance over node type counts and typed edge counts. It distinguishes structural edits without depending on pointer identity or node enumeration order. It is deliberately a coarse structural feature, not graph isomorphism.

A receipt's `admitted` flag means admitted when processed. Later candidates may supersede it. Current membership is the cell's `elite_indices`. `rejected_count` counts candidates not initially admitted, including failed operations and duplicates. Coverage is occupied bins / configured bins. Unique canonical pixel count uses the complete sampled sequence identity, not the recipe count.

## Descriptor v1 definitions

Every descriptor is clamped to [0,1] and quantized to nine decimal places. Values use fixed domains rather than population min/max normalization, so adding candidates does not move previously occupied bins. All inputs are canonical CPU RGBA8.

Luminance is `((54R + 183G + 19B + 128) >> 8)`, multiplied by alpha with integer rounding. Fully transparent hidden colour cannot influence descriptors. First-frame descriptors and temporal descriptors are deliberately distinguished.

| Descriptor | Definition and practical interpretation |
|---|---|
| brightness | Mean alpha-premultiplied integer luminance / 255. |
| contrast | Twice luminance standard deviation / 255; constant images are zero. |
| entropy | Entropy of 16 fixed luminance bins / 4 bits. |
| edge_density | Twice mean absolute horizontal/vertical neighbour luminance difference / 255, clamped. |
| hierarchy | Mean of 2x2, 4x4 and 8x8 block-mean variance divided by total variance; variance below one returns zero. Broad structure survives coarse averaging; fine checker texture does not. |
| anisotropy | Structure tensor anisotropy: sqrt((xx-yy)^2 + 4xy^2)/(xx+yy), using central gradients; zero for no gradients. |
| orientation | Dominant gradient-normal angle from atan2(2xy,xx-yy), mapped to [0,1]. A flat image uses 0.5; 0 and 1 meet circularly. |
| symmetry | One minus mean left-right and top-bottom mirrored luminance error / 255. |
| sparsity | Fraction with premultiplied luminance below 32. This deliberately includes opaque dark space, unlike old Quarry's alpha-only empty-space metric. |
| colour_spread | Mean premultiplied RGB max-minus-min / 255. |
| colour_entropy | Entropy of fixed 4x4x4 premultiplied RGB bins / 6 bits. |
| connectivity | Largest four-connected component / all pixels whose luminance is at least 128; zero if none. |
| repetition | Best contrast-normalized squared-error similarity at horizontal/vertical shifts of 1/8, 1/4 and 1/2 canvas size. Near-flat images return zero. |
| coherence | Sum of adjacent central-gradient dot products divided by summed norm products, clamped to [0,1]; zero without gradients. |
| motion | Mean absolute per-pixel luminance change between consecutive explicit sampled ticks / 255. |
| flicker | Mean absolute whole-frame mean-luminance change between consecutive samples / 255. |

One sampled frame sets motion/flicker to zero as an unmeasured value. Using either as an axis, constraint or objective requires at least two frames. Spatial descriptors remain resolution dependent in detail, despite fixed normalization: comparisons must use identical render dimensions and sample ticks. Bright connectivity is a thresholded image feature, not a proof of a continuous geometric network.

Constructed fixtures test hierarchy sensitivity, quarter-turn anisotropy/hierarchy invariance, orientation sensitivity, transparent-colour invariance, binary contrast/entropy/connectivity reference values, single-pixel degeneracies and checker inversion with full local motion but zero global flicker.

## Checkpoint, recovery and source changes

The immutable manifest embeds all founder recipes, settings, source identity and catalogue identity. The source identity binds the normalized algorithm-source hash and declared separate-multiply-add floating-point contract supplied by CMake, independent of unrelated UI/evidence files. Windows retains its accepted /fp:precise build; research builds explicitly disable implicit multiply/add contraction. The earlier experimental host FMA checkpoints retain their original identity and are rejected by the revised build. Standalone recipes and all accepted Windows semantic versions remain unchanged. This policy binding is not a universal promise about every platform math library; exact cross-platform campaign replay is a separate executed qualification gate. Catalogue identity records node IDs, semantic versions, typed ports, parameter domains/defaults/mutation hints and relations.

A complete epoch is written to a sibling staging file and atomically replaces `<manifest>.checkpoint`. Windows uses MoveFileExW with replacement and write-through. A cancelled or interrupted in-flight epoch never publishes a partial committed prefix. Progress callbacks occur after checkpoint publication. Cancellation commits the whole started epoch, then stops before selecting another frontier.

The checkpoint carries all raw receipts and an FNV corruption checksum. It is not a cryptographic authenticity signature. Resume checks its source/manifest identity, bounded grammar, complete-epoch prefix, recipe identities, normalized descriptor ranges, parent ordering, replayed operations, original frontier selection and archive admission. Mismatches fail explicitly. It never guesses a repair or imports a checkpoint under new source semantics. The immutable recipes can still be rendered independently.

A process-owned single-writer lease prevents two jobs from publishing the same checkpoint concurrently. Windows closes/deletes the lock automatically on process exit; the research host uses an advisory file lock released by the OS after interruption. A leftover unlocked host lock file has no authority. A leftover staging file is disposable: the last published checkpoint remains authoritative.

No persistent discovery thumbnail cache is required by the engine. Regeneration always derives from receipts and the CPU renderer. Native preview caches may be evicted without changing the archive.

## Resource policy

| Boundary | Limit |
|---|---:|
| Founders | 1..32 distinct semantic identities |
| Candidate receipts | 1..4,096 |
| Ordinary epoch size | 1..64 |
| Workers | 1..8 |
| Sample width / height | 1..512 each |
| Temporal samples | 1..4, all within ticks 0..256 |
| Graph nodes / edges / depth | At most 64 / 128 / 32 |
| Topology edit budget | 1..4 |
| Archive axes | 1..3 |
| Total archive elite slots | At most 4,096 |
| Recipe source per candidate | 128 KiB |
| Embedded population recipe source | 16 MiB |
| Whole checkpoint text | 64 MiB |
| Concurrent evaluator estimate | 192 MiB |

The concurrency estimate includes the canonical evaluator's 32-byte-per-pixel-per-node estimate, sampled frame buffers, descriptor buffers, a 16 MiB per-worker allowance, and an explicit previous-state tick multiplier where a feedback boundary is present. It uses the configured maximum graph size when topology edits are enabled. A job exceeding it is refused with instructions to lower workers, dimensions, graph bounds or feedback ticks. This is an admission estimate, not an OS-enforced process-RSS guarantee; report measured peak memory separately. The existing evaluator limits and the new operators' work limits remain active.

Allocation failures caught by the run/evaluator guards and thread-start failures retain the last complete checkpoint. Comprehensive out-of-memory containment is not qualified: the worker copies its sampled recipe before entering the evaluator try block, so an allocation failure there can terminate the process. Recovery uses the last committed complete epoch, as with other process interruption. Actual render attempts, unique sampled pixel identities, duplicates and rejected candidates remain countable.

## Matched baseline and experimental interpretation

The `quarry_baseline` strategy renders the same ordered founder controls, then calls accepted AM-010 `make_job_manifest` and `reconstruct_candidate_recipe` directly. For one founder, discovery receipt i+1 is exactly old Quarry candidate i at the same root seed, radius and sample dimensions. For multiple founders, candidates alternate founders and each founder uses its own successive AM-010 ordinal with the same campaign seed. Baseline mode rejects locks and operator-family restrictions because old AM-010 did not implement them.

Baseline candidates pass through the same descriptor extraction, constraints, archive analysis and sample renderer so coverage is comparable. This isolates candidate generation. It does not claim the added archive-analysis overhead existed in the original Quarry implementation. Record candidate budget, founder controls, actual frame invocations, failed renders, wall time, source, dimensions, ticks, worker count and peak memory. An equal candidate budget is not automatically an equal compute budget; crossovers or topology rejections can reduce render count.

Useful campaigns should span several fixed seeds and starting mechanisms. Preserve adverse results when exploration misses rare bins or archive quality is visually weak. Numerical coverage and diversity are tools for finding work to inspect; they are not substitutes for examining pixels, selecting works, retaining siblings and developing deliberate follow-up branches.

## Integration and verification

The public header is `src/quarry/discovery.hpp`. Build `discovery.cpp`, `discovery_manifest.cpp` and `discovery_descriptors.cpp` into artminer_quarry. The standalone regression executable source is `tests/discovery_search_test.cpp`; it links the same canonical libraries as native production.

The tests cover worker-count byte identity, changed-worker cancel/resume identity, complete ordered lineage and sampled pixel replay, source/recipe/checkpoint mismatches, input limits, invalid graphs, locks, operator prefixes, complete topology locks, incompatible crossover, exact AM-010 baseline reconstruction, explicit duplicates and Unicode paths. They must pass in both strict native configurations before admission. A host interruption while implementing this subsystem is not test evidence; all reported pass/fail status belongs to a named executed build.
