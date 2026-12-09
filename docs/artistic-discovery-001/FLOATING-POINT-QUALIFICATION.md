# Floating-point execution policy and evidence cohorts

**Experimental / Draft / HOLD.** The accepted Windows evaluator remains canonical.

## Observed failure

Exact-source run [48194173780](https://github.com/techrote/artminer/actions/runs/48194173780) passed all 34 Windows Debug and Release tests, portable ZIP extraction, executable-relative startup and clean native shutdown. The additional Linux-to-Windows campaign replay gate passed the first 192 candidate samples, then rejected the architectural-recursion seed20261208 archive during lineage/frontier reconstruction. It did not reach pixel verification for that archive.

The published counterexample contains two full parent/child/AML records. The historical research executable contains a fused multiply-add instruction in parameter mutation1. For candidate22, separate multiplication and addition produces source.offset_x=101051.739491523; contraction produces101051.739491522 after the existing nine-decimal parameter normalization. This is an execution-policy discrepancy, not a new mutation semantic or random stream.

## Correction and preserved evidence

The Windows /fp:precise policy is unchanged. Non-MSVC canonical targets now explicitly use -ffp-contract=off. CMake binds the normalized algorithm-source hash plus the declared separate-multiply-add contract into the discovery source identity. SOURCE.txt includes git_head, algorithm_source, code_source, floating_contract and compiler.

The unchanged algorithm source digest is b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87. The revised binding is dc1b67f7cb581567a6d64b06d7a5173cad3d527827795bf57db311e5cbe1d197.

Historical FMA-host campaigns and study receipts remain unchanged and are labelled historical. Their same-host repeatability and numerical findings remain evidence about that cohort; they are not claimed as Windows-reopen-qualified. Old checkpoints are refused by source identity rather than silently reinterpreted. Existing .amr files remain independently editable and renderable. No old product golden or semantic version is rewritten.

The frozen six founders, three seeds,96-candidate budgets,96-pixel sampling and all strategy settings are retained for the strict-profile rerun. A native Windows36-campaign matrix provides separate primary-platform observations. The Linux-to-Windows all-sample replay gate remains mandatory and has not been weakened.

## System-study transition

Historical manifests retain their recorded expectations. The transition helper records actual new-profile output, requires each declared specimen to render and each recorded recipe identity to remain equal, publishes a separately named new-profile expectation manifest, then independently replays every new expectation in fresh processes. Historical pixel differences are recorded explicitly. Accepted pre-discovery AM goldens continue to run unmodified.

## Limits

An explicit contraction policy closes the identified mutation discrepancy; it does not establish universal equivalence of all math libraries, compiler versions or processors. Actual campaign and curated-art raw-byte replays on the delivered Windows executable determine the qualified evidence. GPU preview remains noncanonical. Hosted-runner tests are not physical-GPU latency or owner artistic admission.
