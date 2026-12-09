# Parameter mutation portability diagnosis

This diagnostic does not accept, repair, normalize, or resume a discovery checkpoint. It calls the existing parameter mutation operator from the frozen production libraries and compares each recorded child with a newly calculated child from its ordered parent.

The Windows cross-platform replay gate at principal commit af722cffd62c55fbe131e0248f0d9a98229f17a9 rejected the architectural-recursion-20261208-archive checkpoint during strict lineage/frontier validation. The preceding architectural-recursion-1031 archive and Quarry baseline campaigns each passed all 96 sampled pixel and descriptor checks. The failed checkpoint SHA256 is e597ed6976649adc51a033240bd35a4f316871ce6d4d91c7aca4b77e360df252, identical to its independently audited first Linux campaign.

The diagnostic distinguishes two hypotheses: a parameter mutation differs across runtimes, or archive pruning chooses a different surviving parent. Neither explanation is presumed before the comparison runs. Numeric differences must be reported exactly; mutation version 1 and its accepted goldens remain unchanged.

## Build and invocation

Build tools/discovery_mutation_probe.cpp as ArtMinerMutationProbe against artminer_quarry, using the same compiler options as the application. It uses the existing production libraries and checks the input source token against discovery_source_identity(). It is a forensic executable, excluded from the portable application package.

Run the independent extractor with Python 3.10 or newer:

```text
python scripts/extract_discovery_mutation_cases.py path/to/campaign.amd diagnostic-cases
ArtMinerMutationProbe diagnostic-cases/cases.txt
```

The output directory must not already exist. The extractor uses the qualified audit parser to validate the manifest, complete checkpoint grammar, FNV checksum and candidate count; it copies exact embedded recipes and AML records. This independent text audit is not the native archive admission or replay gate.

The probe validates the original parent/child semantic identities, replays parameter mutation using the recorded operator version, seed, strength and locks, and compares complete canonical recipe text and AML. Discovery metadata written after mutation is restored from the explicit child receipt solely for this comparison. Differences print the semantic/provenance field diff, both AML records and scalar arithmetic inputs. A separate native-INDEX.amr records the newly calculated result without overwriting the receipt.

For a differing real parameter, SCALAR_TRACE_FIRST_ATTEMPT prints the exact deterministic PCG draw, domain seeds, parameter bounds, current value, strength, logarithms/exponent where applicable, rounding input and rounded result. This trace is explicitly the first mutation attempt; the production function remains authoritative and can use up to 32 validation retries. No alternate arithmetic is substituted.

Exit status 0 means all supplied parameter cases matched, 1 means at least one differed or was rejected, and 2 means malformed/unsupported input or another diagnostic error. A passing result only excludes recorded parameter mutations as the cause; it does not qualify archive frontier selection or cross-platform pixel equality.

## Local qualification

The extractor exported all 95 parameter cases from the actual failed checkpoint and retained its exact manifest identity bc9776e3c86cbb31 and source token b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87. The C++ file was checked with GCC C++20 strict warnings and syntax-only compilation. Cross-platform results are recorded separately after execution.

## Confirmed Linux contraction counterexample

The actual af722 Linux executable (artifact 16233256232, SHA256 d3aca3d466501a738defb21178c92512b860f5cbcc79271d1d2c15a78a1fa138) contains vfmadd213sd at address 0x12584c in core::mutate_recipe_parameters. It fuses the last multiplication of the linear delta with addition of the current parameter. The independently downloaded executable replayed all 96 candidates of the failed campaign on Linux.

For candidate 22, source.offset_x starts at -42403.939347714 and has span 2000000, strength 0.18 and PCG draw 3858976562. The coefficient after signed_unit * 0.5 * strength is exactly hexadecimal 0x1.25cc174851eb8p-4. Separate multiplication and addition yield 101051.7394915225, whose scaled value is exactly 101051739491522.5 and rounds to 101051.739491523. Explicit fma yields 101051.73949152249, whose scaled value is 101051739491522.48 and rounds to the recorded 101051.739491522. Candidate 78 supplies a second concrete instance with the same mechanism.

The tiny standalone tools/discovery_mutation_scalar_probe.cpp forces separate operations through a volatile intermediate and compares them with explicit std::fma. GCC 14.2.0 at -O3 reproduces both differences. The complete input recipes, AML records, instruction excerpt and exact decimal/hexadecimal output are recorded in mutation-portability-linux-counterexample.json. The Windows first-difference probe is still pending; its outcome must be recorded before attributing the complete gate failure to this mechanism.

Compiler arithmetic policy is therefore part of reproducibility evidence. Equal source digests alone do not establish cross-toolchain mutation equivalence. The accepted Windows operator arithmetic and strict archive validation remain unchanged.

## Source-bound candidate22 regression and native observation

The existing discovery_search_test now embeds the exact historical parent8, verifies parent semantic fingerprint 9bd3a72c22adcd0da1921106a0b169d8, and invokes parameter mutation operator1 with seed17452683708703465810 and strength0.18. It requires source.offset_x to equal 101051.739491523 exactly. It leaves every pre-existing expected value, operator version and engine algorithm unchanged. A failure remains evidence and is not grounds to edit the expected value.

The equivalent machine-readable input is mutation-portability-case22.json. Its execution source is explicitly dc1b67f7cb581567a6d64b06d7a5173cad3d527827795bf57db311e5cbe1d197 under separate-multiply-add-v1. Its parent recipe is unchanged historical input, with original provenance preserved. It does not import the old checkpoint or relabel its source identity.

```text
python scripts/prepare_discovery_mutation_case.py docs/artistic-discovery-001/mutation-portability-case22.json scalar-diagnostic
ArtMinerMutationProbe --scalar-case scalar-diagnostic/case.txt
```

The probe strictly requires the case's execution-source identity to match its compiled libraries. It writes native-22.amr, native-22.aml and native-22.json, preserving the actually observed full child identity and exact scalar result. The complete native child fingerprint is deliberately not prefilled in the case. Exit0 requires the fixed expected scalar; exit1 preserves a mismatch, and exit2 indicates malformed input or another diagnostic error. Prior observations are never overwritten.

For the old-package fresh-directory campaign experiment, scripts/compare_discovery_checkpoints.py accepts two byte-identical manifests with equal complete candidate counts. It independently checks both text/checksum schemas, reports the first changed candidate and fields, and preserves both full child recipes, AML records and immediate parent recipes. This remains a forensic comparison. It does not bypass native archive validation.
