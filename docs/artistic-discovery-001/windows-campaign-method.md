# Native Windows campaign evidence

This developer helper reruns the frozen six-founder, three-seed, two-strategy plan using the extracted Windows x64 package. It does not alter the native algorithms, founders, candidate budget, descriptor settings, mutation families, worker count or search order.

The research-host campaigns remain separate evidence. One cross-platform checkpoint replay failed during reconstruction of candidate lineage/frontier under the Windows executable; that failure does not by itself identify which arithmetic or selection operation differs. The Windows campaign cohort must therefore retain its own platform, source and binary identities. A successful native rerun establishes native reproducibility; it does not erase or resolve the cross-platform finding.

## Execute against an extracted package

Run from a checkout containing the frozen plan and founder directory:

~~~text
python scripts/discovery_campaigns_windows.py --exe extracted/ArtMiner-Discovery-001-win-x64/ArtMiner.exe --output native-windows-campaigns
python scripts/review_discovery_campaigns.py native-windows-campaigns native-windows-review
~~~

The runner requires the package's adjacent SOURCE.txt and matches its algorithm-source hash to the predeclared plan. It records the entire source identity, executable SHA-256, frozen founder hashes, plan hash and observer environment before creating campaigns. It does not use discovery-dump, a research-only command.

Every planned run invokes native discovery create, run and receipts. A separate process then executes discovery replay campaign.amd all --pixels. The runner requires all planned candidate replay lines, their order, and the native sampled-pixel verification marker or explicit no-recorded-render status. Verified sampled candidates, replayed recipes without a recorded render, and explicit rejected-mutation receipts are counted separately and joined to the receipt export. Every index must appear once in order. A rejected-mutation line must exactly match its stored rejection disposition and must have no recorded pixels; it is never claimed as a successful recipe or pixel replay. Native replay also checks reconstructed recipes, ordered lineage, descriptors and checkpoint semantics. Search failures remain in runs.json and the helper returns failure after retaining the complete declared cohort.

The resulting directory has the same plan.json, founders, runs.json, per-run campaign.amd/checkpoint, receipts.tsv, run.log and run.timing.json layout consumed by the independent metrics helper. Every invocation also retains its original binary stdout/stderr log and timing receipt under attempts. Receipt exports have separate immutable copies. Presentation and selected gallery export are separate operations.

## Process measurements

The helper keeps CPython Popen's actual Windows process handle alive through the final queries. It never opens a recycled process ID.

GetProcessTimes supplies user and kernel CPU durations after exit, in native 100 ns units converted to seconds. These cover all threads in the ArtMiner process and exclude Python, other processes and descendants. GetProcessMemoryInfo supplies the operating system's PeakWorkingSetSize. The helper queries immediately, requests another query every 5 ms while alive, and tries once more after exit. It retains the maximum successfully observed native peak and the actual maximum polling gap. Failed memory queries and a failed final CPU query remain explicit fields.

The compatibility key peak_rss_kib means observed Windows PeakWorkingSetSize divided by 1024. This includes resident mapped/shared pages and is not private committed memory or the Unix ru_maxrss contract. If the final query fails, a short peak after the last successful sample may be missed. A campaign with no positive observed working set or no final CPU measurement fails the measurement gate. The observer itself adds host work excluded from native CPU; both compared strategies use the same observation method.

Wall time includes process startup, execution and output draining. Progress-event timestamps identify when the Python reader received a line. Native CRT buffering can postpone those lines, so they provide only loose availability bounds. They do not measure exact candidate-render time or the moment an artist found a result interesting. Replay and receipt-export times are separate from generation timing.

These are hosted Windows CPU measurements. They do not establish physical GPU throughput, interactive latency, calibrated visual appearance or owner artistic admission.

## Interrupted execution and resume

The native evaluator remains responsible for complete-epoch checkpoints and its single-writer lease. A helper timeout terminates that one process and preserves its native checkpoint and logs. The default timeout is 600 seconds per invocation and can be selected explicitly within the helper's bounded range.

The --resume option requires the identical executable, package source identity, frozen founder bytes and plan. Completed campaign and checkpoint hashes must still match. Every resumed run exports fresh receipts and repeats native all-candidate pixel replay; a completed generation may reuse its prior measurement. Observer sessions and every attempt are preserved.

A continuation of an incomplete generation records only that invocation's CPU and wall time in the ordinary run timing file. Earlier attempts remain available separately, fresh_generation_measurement is false, and the run timing receipt carries complete_campaign_timing=false. The independent metrics helper rejects that receipt for matched full-campaign timing comparisons. Such a continuation must not be presented as a fresh full-budget timing comparison. A process killed with the Python observer may lack a final CPU receipt; no measurement is invented.

## Qualification boundary

The helper's Python syntax/import, frozen command construction, complete replay ordering and partial-campaign rejection were exercised on the research host. Actual Windows API queries, all 36 native campaigns, and independent native replay are Windows CI gates. Their eventual results must be reported against the exact executed source and binary.
