# Expressive discovery systems, version 1

These four operators extend the ArtMiner catalog above the generic `artminer_engine` boundary. They produce real scalar fields consumed by the existing palette, image, material and glyph workflows. No new dependency, recipe schema, global random generator, hidden simulation clock, or ordinary graph-cycle exception is introduced.

The existing schema/evaluator remain version 1. Every new node has its own explicit type ID and node semantic version 1. Existing node evaluation and random-stream addresses are unchanged. New operators are CPU canonical; no GPU evaluator is advertised.

## Operator contracts

| Stable ID | Required scalar inputs | State | Mechanism |
| --- | --- | --- | --- |
| `core.discovery.recursive_fold` | `source` | Stateless | Bounded spatial recurrence folds, rotates, expands and translates coordinates; a source-coupled orbit trap observes the hierarchy. |
| `core.discovery.curl_transport` | `source`, `potential` | Stateless | Midpoint backtracing integrates or deposits source samples along a potential-derived velocity field. |
| `core.discovery.colonization` | `source` | Explicit fixed tick | Source-weighted attraction sites steer a connected branching graph, with descendant-weighted taper. |
| `core.discovery.coupled_lattice` | `source` | Explicit fixed tick | Synchronously coupled activator/recovery fields with environmental forcing and directional diffusion. |

Every output is `value : ScalarField`. Input samples are clamped to [0,1]; nonfinite values are rejected. Outputs are finite in [0,1]. A signed-distance source should be explicitly remapped or thresholded when its negative region is meant to carry information.

### Recursive fold

At each iteration the current coordinate is rotated and mirrored. The kaleidoscope variant additionally exchanges coordinates to fold across the diagonal. The resulting coordinate is expanded by scale and shifted by offset_x/y; a source sample modulates those shifts in opposite directions. The complete orbit is observed through the minimum distance to a ring, offset cross or box boundary. A rational distance profile controlled by sharpness produces the output; texture blends weighted source observations into it.

Iteration count, zoom, scale, angle, offsets, source coupling, trap geometry and sharpness are separate semantic parameters. They are not aliases for old noise presets. Domain escape at absolute coordinate 1024 is a defined early stop. At most 24 iterations are admitted. Source sampling uses explicit repeat boundaries.

Low source coupling preserves architectural hierarchy; higher coupling breaks repeated symmetries. Setting texture and source_coupling to zero gives pure geometric recurrence independent of input values. The result can condition growth or dynamics, rather than only becoming an image.

### Curl transport

Central differences of normalized potential form gradient (gx,gy). The bounded velocity is:

`((-gy*curl + gx*attraction), (gx*curl + gy*attraction)) / (1 + length(gradient))`

The gradient is measured in normalized-coordinate units. Flow distance is not silently tied to thumbnail pixel spacing. Every trajectory takes a midpoint step, then samples the source through explicit repeat or clamp boundaries. Average integrates weighted samples, maximum deposits bright filaments, and minimum carves dark filaments. Decay controls distant observations; mix=0 is exact source identity. Zero curl and attraction preserve the source. At most 64 steps are admitted.

Transport is a spatial operator. Its steps parameter is a graph operation budget, not a hidden simulation clock. Animating a growing source through a fixed potential has different semantics from changing transport steps.

### Colonization

Attraction sites derive from model-owned addresses (node seed, attractor ID, attempt). Each site has at most eight source-weighted rejection attempts. If none succeeds, the highest-density sampled location is retained. This fallback is deterministic and part of version 1. Initial roots form a ring around the explicit center, with a seeded phase and explicit radius.

At each tick live attractors select the nearest existing node; ties retain the lower stable node ID. Nearby sites are consumed. Sites within the influence radius contribute a unit direction to their nearest node. The next branch direction blends this sum with the previous heading and vertical tropism. Growth decisions use only the tick's existing nodes; newly appended nodes cannot attract sites until the next tick. Sibling proximity prevents repeated identical branches. Node order is creation order.

There are at most 512 attractors, 1024 nodes, eight roots and 256 ticks, subject to work limits. Growth stops when no new node can be added or the node cap is reached. Descendant mass is accumulated in reverse creation order and controls a bounded taper multiplier. The resulting normalized-coordinate graph is rasterized using segment distance, pixel-sized antialias transitions and maximum coverage at overlaps. Bed explicitly mixes the source underneath it.

This attraction/inhibition mechanism is distinct from a random walker. Unsuitable source/control settings can stall growth; an archive should preserve that adverse outcome rather than label every seed an organism.

### Coupled lattice

Two signed fields, activator a and inhibitor/recovery b, evolve under a source-conditioned environment e. One synchronous update is:

`a_next = clamp(a + dt*(a - a^3/3 - b + e + diffusion*L(a)), -3, 3)`

`b_next = clamp(b + dt*(recovery*(a + bias - damping*b) + inhibitor_spread*L(b)), -3, 3)`

The Laplacian is a convex horizontal/vertical neighbour average minus the center. Anisotropy changes those directional weights; they remain nonnegative over the legal domain. The environment is `drive + source_gain*(source-0.5)`. Initial state derives from the source plus model-owned per-cell noise. Observe selects activator, inhibitor or their difference, followed by explicit contrast remapping.

The semantic internal lattice is independent of output dimensions: 16–256 square cells and at most 512 ticks, subject to work limits. Bilinear reconstruction produces the output image. A larger export does not silently shrink the physical neighbourhood. The upstream source is still sampled at the requested raster dimensions; changing output dimensions is not claimed to leave every resolution-dependent source bit-identical.

This excitable/recovery system uses a different reaction law and coupling structure from the existing Gray–Scott node. Oscillation, propagation, saturation, decay and stationary outcomes are legitimate. No physical biological fidelity or automatic artistic merit is claimed.

## Tick and composition semantics

Still evaluation uses the complete recipe, including each new temporal node's stored tick. Fixed-tick evaluation through `render_animation_reference`, sequence export and explicit-tick material export replaces only reachable new temporal nodes' observation ticks with the requested absolute tick, then runs the same canonical scalar evaluator. Tick zero reconstructs initial state. Existing growth nodes retain their established local-tick meaning.

The new systems compose with existing noise, fields, palette, quantization and image stages. Interactions include recurrence → lattice, recurrence → colonization and colonization → curl transport. Ordinary graph cycles remain invalid.

Each temporal node reconstructs its own internal history from tick zero using the scalar input for the requested observation. A temporal-to-temporal chain therefore composes snapshots: the upstream field observed at tick T remains fixed during the downstream node's T-step reconstruction. It does not feed the upstream field's earlier tick history into each downstream update. The two fields inside coupled_lattice do evolve synchronously at every internal tick. Cross-node history coupling would require its own explicit versioned execution contract.

Particle, palette-clock, analytic-loop and delay-boundary branches cannot currently be mixed into the new fixed-tick path. These mixtures fail explicitly. Unsupported or excessive ticks are never silently retried as stills; material/export fallbacks propagate discovery errors. Static material conversion retains the recipe's stored observation tick, while explicit-tick conversion passes through its requested tick.

No perfect-loop claim is made for accumulated new systems. Existing loop validation rejects unsupported state-closure claims.

## Bounds and estimates

`estimate_discovery_resources` exposes deterministic work and incremental-memory estimates before allocation. Work units describe bounded iteration, sampling, nearest-node and raster operations, not CPU cycles or timing claims.

| Boundary | Limit or estimate |
| --- | --- |
| Per operator work | 134,217,728 work units |
| Combined new-operator graph work | 268,435,456 work units |
| Static raster | Existing 4,194,304-pixel limit |
| Explicit-tick raster | Existing 1,048,576-pixel animation limit |
| Combined memory estimate | Existing 768 MiB canonical ceiling, including added discovery storage |
| Recursive fold | pixels*(iterations+1) work; 8*pixels incremental bytes |
| Curl transport | pixels*(3*steps+1) work; 24*pixels incremental bytes |
| Colonization | Conservative attractor/node/tick work, sibling comparisons and segment raster bounds; bounded tree/site arrays |
| Coupled lattice | 10*lattice_cells*(tick+1)+pixels work; five double lattice fields plus the output |

The colonization estimate includes antialias reach on rectangular and single-row rasters. Public low-level evaluation independently checks parameter types, domains, versions, finite input spans and dimensions. Legal catalog values can describe an over-budget combination; that combination fails before simulation. Catalog legality is not an unlimited-execution promise.

## Starting recipes

The twelve editable recipes under `examples/discovery/` are starting systems for excavation, not automatically accepted works.

| Recipe | Main interaction |
| --- | --- |
| architectural-recursion.amr | Shallow oblique mirror fold + clear box orbit-trap hierarchy |
| crystalline-recursion.amr | Kaleidoscopic hierarchy + cellular source + cross traps |
| orbital-ecology.amr | Ring hierarchy + multiscale coupling |
| dendritic-estuary.amr | Density-conditioned network + directional growth |
| mycelial-cartography.amr | Several colonies + cellular density + taper |
| woven-currents.amr | Recursive architecture + cellular curl deposition |
| filament-delta.amr | Network growth + independent flow deposition |
| excitable-islands.amr | Cellular forcing + anisotropic membrane |
| membrane-terraces.amr | Coupled dynamics + quantized phase boundaries |
| living-vaults.amr | Recursive geometry conditioning an evolving membrane |
| self-woven-organism.amr | Adverse low-contrast control: coupled membrane transported through recursive flow |
| underground-atlas.amr | Architectural recurrence conditioning network sites |

Temporal seeds carry explicit stored observations. Excitable islands now uses the visually developed tick64 branch; the membrane and civic starters use reviewed earlier/directional observations. The original636 founders remain embedded in the experiment and campaign evidence. Direct fixed-tick sampling at zero reconstructs reset states; the studio's one-frame tick-zero convention instead requests the stored observation and is labelled visibly. Tick and lattice size are not silently changed by parameter mutation; artists can edit them explicitly.

## Qualification

`tests/discovery_systems_test.cpp` covers deterministic replay after serialization and storage-order changes, seed sensitivity, exact transport identities, reset/nonmonotonic observations, cache eviction, common material/export tick behavior, mutation locks, every declared single-parameter boundary, unsupported versions, malformed fields, graph types/cycles, one-cell rasters and resource rejection. Existing growth/motion goldens remain intact.

The first integrated source eaa7886258faad7fe9368c3cd677890764066fec passed all34 Windows Debug and Release tests in [CIrun48186351162](https://github.com/techrote/artminer/actions/runs/48186351162). Source63695a874ed6b6c926d0f4d11e32edde6cb4d9a5 passed the nine applicable research/core tests in [CIrun48187628804](https://github.com/techrote/artminer/actions/runs/48187628804), and its actual Release evaluator produced the recorded studies. These are named historical checkpoints; the integrated mission report records the final exact-source gates.

[Systems curation and development](artistic-discovery-001/SYSTEMS-CURATION.md) links the editable selected works, actual raw study receipts, temporal plateaus, material compatibility observations, rejected mechanisms and concrete native lock/excavation workflows. No physical-GPU performance or owner artistic admission is inferred from these CPU renders.
