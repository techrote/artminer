# Discovery Studio (experimental)

Discovery Studio is a native Win32 window opened from the ordinary specimen
browser with **Discovery Studio (D)** or **Explore > Discovery Studio**. It
receives the current complete recipe and the browser's parameter/group locks.
The browser stays usable, and an explicit **Edit selected** action promotes a
replayed specimen into its normal editable history.

## Owner workflow

1. Open an example or a saved .amr recipe in the browser. Lock values or logical
   groups that should survive exploration, then press D.
2. Choose a seed and candidate budget, sampled side length, worker count,
   mutation radius and founder exploration fraction. Two descriptor axes define
   the archive grid. Their bounds and bin counts are explicit. The optional
   Require row narrows admission to a descriptor interval.
3. Enable the allowed mutation families. Topology and crossover are opt-in.
   Allowed types restrict edits to the selected operator families. Node and
   parameter locks are separate; an imported group lock continues to apply even
   when a value's individual lock is toggled off. Clear locks resets all three
   lock families for the next search, including locks imported from another seed.
4. Start New search. Progress reports committed candidates, occupied bins, elite
   count and near duplicates. Cancel stops at the engine's durable epoch boundary.
   Run / resume always uses the manifest's saved settings. Changing controls
   affects only a subsequent New search.
5. Inspect the paged archive elites or switch to all receipts, including
   rejections. Click a descriptor bin to filter; click it again or double-click
   to reset. Select a specimen to inspect its full descriptor vector, graph,
   mutation seed, ordered parents, disposition and semantic difference from
   parent A. Parent thumbnails navigate to those actual recorded parents.
6. Use Centre selected to start a more local search with that specimen as the
   next founder and radius 0.12. Adjust locks before New search. Back/Forward
   reopen earlier campaign manifests without deleting branches.
7. Save .amr, Favourite or Edit selected. These actions replay the operation and
   check the semantic fingerprint before promotion. Saved recipes are ordinary
   standalone recipes; reopening them does not require an archive. Export full
   PNG uses the recipe's recorded output dimensions and the common transactional
   exporter, with provenance and checksums. Existing completed export directories
   are never overwritten.

The two Pareto objectives are exposed measurements, both maximized in this
initial UI. They do not establish artistic worth. Human curation and numerical
archive admission remain distinct.

## Observation receipts in standalone recipes

Save .amr, Favourite and Edit selected add observation metadata while preserving
the candidate's semantic recipe fingerprint. The shared receipt keys are
`discovery.sample_mode` (`stored` or `explicit-ticks`),
`discovery.sample_first_tick`, `discovery.sample_frame_count`,
`discovery.sample_tick_stride`, `discovery.sample_width`,
`discovery.sample_height`, and `discovery.sample_pixel_fingerprint`. All values
are strings. The specimen details show the actual manifest sampling context even
when visible controls have been changed for a later search.

A promoted recipe retains its stored observation parameters. For an explicit
tick campaign, the ordinary browser states that it is showing the stored recipe
observation and identifies the campaign's first sampled tick. The selected tick
is never silently baked into graph parameters. Reproduce a selected observation
at the recipe's full recorded output dimensions with, for example:

```text
ArtMiner.exe render-tick selected.amr 64 selected-tick64.png
```

Use the receipt's actual first tick in place of 64. Stored mode uses the ordinary
`ArtMiner.exe render selected.amr selected.png` command. The search pixel
fingerprint belongs to its recorded sampled dimensions and complete frame
schedule; it is not a full-resolution single-frame fingerprint.

## Temporal sampling and presentation

Tick, Frames and Stride are explicit search sampling controls. A one-frame
sample at tick zero uses the ordinary static/workflow evaluator; requesting
multiple frames or a nonzero first tick uses the fixed-tick workflow evaluator.
The first sampled frame is shown in the archive. Sequence export and playback
remain available through the existing animation/export workflows after saving
or promoting the recipe. The visible sampling note makes this convention explicit;
to observe the initial state at tick zero, request at least two frames starting at
zero. Temporal discovery nodes compose observation snapshots: an upstream field
sampled at tick T remains fixed during a downstream node's internal reconstruction.
This is not a whole-graph evolving field history.

Archive tiles are rendered canonically at the exact sampled dimensions. The
large selected view and parent views are canonical CPU previews at 320- and
128-pixel maximum side lengths respectively. These display samples are not
claimed to have the same pixel fingerprint as the search sample or full-size
export. Native images are explicitly displayed over black. GDI thumbnails
composite straight RGBA into an opaque display copy, and the D3D11 window copy
shader composites at presentation. Cached canonical RGBA bytes, fingerprints,
offscreen evaluator results and exported alpha remain unchanged. No GPU
approximation is used as discovery evidence.

After promotion, the ordinary browser caps unsupported-GPU CPU displays at a
384-pixel maximum side length. Its title and status explicitly identify the CPU
display sample and recorded full-output dimensions. This temporary display copy
does not alter the editable recipe, its fingerprint, saved files or export size.
A failed preview still leaves the parameter inspector available for editing.

## Bounded work, cancellation and recovery

Search execution uses the shared discovery API, not a second GUI search
implementation. Whole-epoch snapshots are coalesced into one pending view;
presentation polling never changes engine order or recipe identity. The current
archive remains immutable while an engine thread publishes a replacement view.
Only one search and one export can run per studio window.

The preview worker accepts at most 20 current-page requests, with 1..4 workers
(the studio uses two). Requests cap the maximum image dimension at 512, graph
nodes at 512, and ticks at the canonical animation limit. Before rendering it
checks a conservative pixel/node working-set estimate against 256 MiB per
worker; canonical evaluator limits still apply. This estimate is an admission
bound, not a measured process-peak-memory claim.

The default disposable preview cache holds at most 48 images and 16 MiB of
RGBA8 data. The cache key includes the sampled recipe fingerprint and explicit
still/tick mode. Changing a page increments a generation, clears obsolete
queued requests, and discards completions from the old page. The completion
mailbox contains at most one current page. Clear previews discards only derived
data. Source recipes and durable search receipts are untouched.

Closing requests cancellation and continues processing native messages until
bounded work stops. Closing the parent browser asks the studio to close first.
The normal browser shortcuts are scoped to browser controls so typing in a
studio edit cannot accidentally mutate the browser's recipe.

Campaigns are stored in recipes/discovery beneath the selected portable
workspace. Open archive validates the saved manifest and checkpoint before
display. A saved manifest with no committed candidates reopens as an empty,
resumable campaign. Malformed checkpoints and changed source or manifest identities
produce an error; the UI does not guess a replacement identity.

## Qualification

The portable discovery-preview regression executable checks canonical pixel
equality, one/four-worker equivalence, cache deletion and eviction, distinct
still/tick cache keys, replaced-page rejection, cancellation and input limits.
A four-pixel alpha fixture verifies transparent, half-alpha, opaque and faint
pixels on black without modifying canonical image bytes or fingerprints.
It also verifies that bounding a browser CPU display preserves the complete
original serialized recipe and changes only temporary output dimensions.

The Windows native studio regression executable opens the actual modeless
window and operates its visible controls. It exercises search, Unicode workspace
persistence, full-recipe promotion, favourites, PNG export, cancellation/resume,
standalone observation receipts in stored and explicit-tick modes, unchanged
semantic identity after annotation,
campaign history and shutdown while a third campaign is active. That close test
waits for real committed work, checks prompt message dispatch, and reopens the
valid incomplete checkpoint after the window drains its workers. It also checks that every visible control fits a
1024 by 768 window, matching the smaller desktop encountered on the CI runner. It attempts a PrintWindow BMP capture for visual
review and explicitly reports when runner capture is unavailable. This is a
native interaction test, not a physical-GPU or 60 Hz performance qualification.

A second, isolated native interaction loads the actual source-matched
woven-currents example, searches eight 64-pixel specimens with one worker,
promotes a graph retaining the new discovery operators, persists a favourite
and verifies its standalone observation receipt. It captures
`discovery-studio-woven.bmp` for direct review of new-system artwork in the
ordinary studio controls. The original radial-fixture regression remains intact.

Physical desktop readability, long authoring sessions and owner artistic
acceptance remain separate evaluation gates.
