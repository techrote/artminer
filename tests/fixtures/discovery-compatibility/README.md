# Frozen topology replay receipts

Four TSV files contain 32 seeds each, captured against current main
57cb37526b708a9b88b9dbd82a88a1d7b394e152 before discovery catalogue expansion.
The actual unchanged topology implementation used operator version 1, one edit,
default limits and no locks. Only unused helper functions and explicit empty
aggregate defaults had been cleaned up for GCC.

The complete input recipe is the corresponding original file in examples/.
Rows contain seed and semantic fingerprint; unsuccessful edits retain ERROR
and the actual diagnostic. The test compares all 128 records, then demonstrates
that an artificial discovery entry is excluded by v1, admitted by v2 and replayed
through versioned lineage.

Do not regenerate these fixtures to hide drift. Old results require preserved
v1 replay even when a new catalogue version is introduced.
