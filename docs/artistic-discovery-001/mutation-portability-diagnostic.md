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
