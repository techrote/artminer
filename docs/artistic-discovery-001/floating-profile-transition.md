# Floating-point profile transition: source report correction

The exploratory studies recorded before this correction were rendered by the GNU research executable from source 63695a874ed6b6c926d0f4d11e32edde6cb4d9a5, with algorithm code identity b5b337769f2a1809acfd3b02e395fb9d26cbba0338d32d3d073311320058ef87. Its historical pixel fingerprints, render receipts, selection notes and adverse findings remain preserved. They describe that executed host profile; they are not final Windows or corrected-profile pixel goldens.

The corrected policy explicitly requires separate-multiply-add-v1 and records code source, floating-point contract, compiler identity and the resulting algorithm-source identity. This compiler policy does not edit the retained .amr recipes or their stored parameters, dimensions and observation ticks. Where a historical semantic recipe fingerprint exists, qualification requires it to remain identical. The final corpus receives newly measured pixel identities from the corrected executable; a difference from a historical host pixel fingerprint is recorded as a profile transition, without silently replacing the old evidence.

The transition helper renders every declared specimen at its original dimensions and explicit tick, rejects incomplete studies, and writes a separate strict-study.json using only actual receipts. It then launches a second rendering pass with --verify against that newly measured manifest. Historical manifests are never passed as strict-profile pixel goldens or rewritten in place. Numerical replay does not replace visual review of the corrected outputs.

## Exact CI replacement

Keep scripts/discovery_studies.py as the current starter presentation step. It has no historical --verify mode and samples the current top-level examples at its selected presentation size. Its success alone does not prove all starters rendered, because its present failure rule only rejects an entirely empty result.

Replace the old focused-study loop that invokes discovery_system_studies.py --verify directly on historical manifests with:

~~~sh
for study in systems-study-01 systems-study-02 systems-study-03 systems-study-04 systems-study-05 systems-polished-01 systems-temporal-01 systems-selected-01 systems-material-01 systems-material-polished-01 systems-material-temporal-01 systems-starters-developed-01; do
  python3 scripts/discovery_profile_transition.py \
    --exe build-research/ArtMinerResearch \
    --manifest "docs/artistic-discovery-001/experiments/$study.json" \
    --output "build-research/profile-transition/$study" || exit $?
done
~~~

Upload the complete build-research/profile-transition directory on success or failure. Each study contains its untouched historical specification, build-source sidecar, observations, comparison table, separately derived strict manifest, second-pass replay and full logs. Contact images are artifact presentation files; the wrapper prints a compact per-study summary rather than duplicating large base64 payloads into CI logs.

The wrapper requires the source sidecar's floating_contract to be separate-multiply-add-v1, code_source to remain the historical frozen algorithm code hash, and algorithm_source to equal the current predeclared campaign plan. A different executable policy or changed algorithm code fails explicitly. Native Windows campaign replay remains a separate gate; this helper currently uses the research renderer CLI.
