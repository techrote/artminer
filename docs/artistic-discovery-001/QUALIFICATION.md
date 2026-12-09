# Discovery 001 qualification and remaining acceptance gates

**Experimental / Draft / HOLD.** This is an experimental extension of the accepted
Windows-native ArtMiner 1.0 line. It does not replace the historical AM-015 release
record or grant owner artistic admission.

## Source and execution boundaries

The implementation starts at accepted main 57cb37526b708a9b88b9dbd82a88a1d7b394e152
and preserves the generic artminer_engine seam established by PR 35. The neutral
target has no discovery policy, artist descriptor, Win32 or image-operator dependency.
Small generic initialization/Result construction fixes support strict host compilation.
All four new operator types live in ArtMiner's catalogue and evaluator layers.

Old parameter, seed, crossover and ordinary topology version 1 semantics remain
unchanged on the accepted Windows build. Expanded topology is explicit version 2;
128 recorded pre-expansion topology results guard the old catalogue. Old .amr
files do not depend on discovery checkpoints.

The Windows build remains /fp:precise. Research builds explicitly disable implicit
multiply/add contraction after a real cross-platform mutation failure. The code
and arithmetic-contract binding is documented in FLOATING-POINT-QUALIFICATION.md.
Historical research checkpoints retain their identity and are not silently migrated.

## Required automated qualification

The exact candidate head must complete:

- strict Windows x64 Release and Debug builds and all 34 CTest checks;
- the nine applicable host core tests using the same canonical libraries;
- native and host arithmetic counterexample diagnostics;
- all 36 frozen 96-candidate campaigns under each platform, retaining raw manifests,
  checkpoints, receipts, invocation timing and failure records;
- independent Windows replay of every recorded host campaign sample;
- all 123 historical system-study observations remeasured and independently replayed
  under the explicit current profile, with unchanged recipe identities required;
- selected gallery stills, larger editions and all declared temporal observations
  rendered and independently exported by the packaged Windows executable;
- actual portable ZIP extraction, complete inventory, Unicode path handling,
  executable-relative startup and clean native close.

The native studio regression operates real Win32 controls. It covers the selected
archive, parent/detail display, saving, favourites, edit promotion, export,
cancellation/resume, active close with a durable prefix, small-window layout and a
real woven-system render. This is executable native interaction evidence, distinct
from a static contact sheet.

## Recovery and limits

Search regression covers worker-count and cancellation/resume byte identity,
source/recipe/checkpoint mismatch rejection, malformed inputs, graph type errors,
locked topology, incompatible crossover and bounded memory admission.
The constrained campaign additionally kills a real running process after its first
durable publication, resumes with a changed worker count, and compares the entire
final checkpoint against uninterrupted execution.

The 192 MiB concurrent estimate is a resource admission rule, not an OS-enforced
working-set cap. Allocation failures caught by the guards preserve committed
state; comprehensive out-of-memory fault containment has not been qualified.
A worker recipe copy before the inner evaluator guard can terminate the process
on allocation failure. The last committed epoch remains the recovery boundary.

Operator work bounds are fixed; larger outputs that exceed them are rejected.
We did not relax ceilings to manufacture a polished edition. Resolution is part
of recipe identity and can change sampled geometry, so each larger edition has
its own .amr file and recorded parent.

## Interpretation and open gates

Archive coverage, descriptor distance and Pareto admission guide exploration.
They do not score artistic worth. Near-duplicate filtering and visual selection
remain separate. The baseline can produce strong selected work, and the archive
can admit uninteresting flat or noisy specimens. Rejected candidates and plateau
frames are retained as adverse evidence.

Matched comparisons have equal candidate/render budgets, fixed founder/seed pairs,
dimensions and observations. CPU time and resident memory are measured separately;
the runs are not represented as identical CPU-second budgets. Windows peak working
set and Linux ru_maxrss have different measurement contracts and are not pooled.

Hosted Windows tests do not qualify physical GPU latency, monitor colour,
screen-reader ergonomics or a multi-hour owner authoring session. GPU preview is
explicitly noncanonical. Physical-hardware presentation review and owner artistic
selection remain open. The repository licence remains unresolved; this work
introduces no external art assets or invented licence.

The PR must remain Draft/HOLD and unmerged until the owner chooses its disposition.
