#!/usr/bin/env python3
"""Materialize the explicit source-bound scalar diagnostic case without importing an archive."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    case=json.loads(args.case.read_text(encoding="utf-8"))
    if case["schema"]!="artminer.parameter-mutation-scalar-case.v1":
        raise ValueError("unsupported scalar case schema")
    if not re.fullmatch("[0-9a-f]{64}",case["execution_source_identity"]):
        raise ValueError("invalid explicit execution source identity")
    if not re.fullmatch("[0-9a-f]{32}",case["parent_fingerprint"]):
        raise ValueError("invalid parent identity")
    for field in ("node","name"):
        if not re.fullmatch("[A-Za-z0-9_.-]+",case["expected_parameter"][field]):
            raise ValueError("invalid scalar parameter address")
    args.output.mkdir(parents=True,exist_ok=False)
    parent=case["parent_recipe"]
    (args.output/"parent.amr").write_text(parent,encoding="utf-8",newline="\n")
    target=case["expected_parameter"]
    text=(f'ARTMINER_MUTATION_SCALAR_CASE_1\n'
          f'source {case["execution_source_identity"]}\n'
          f'index {case["case_index"]}\n'
          f'parent "parent.amr"\n'
          f'parent_fingerprint {case["parent_fingerprint"]}\n'
          f'operator {case["operator_version"]}\n'
          f'seed {case["operation_seed"]}\n'
          f'strength {case["strength"]:.17g}\n'
          f'parameter "{target["node"]}" "{target["name"]}" {target["value"]:.17g}\n')
    (args.output/"case.txt").write_text(text,encoding="utf-8",newline="\n")
    print(json.dumps({"case":case["case_index"],"source":case["execution_source_identity"],
                      "parent_sha256":hashlib.sha256(parent.encode()).hexdigest(),
                      "path":str(args.output/"case.txt")}))
    return 0


if __name__=="__main__":
    try:sys.exit(main())
    except (ValueError,KeyError,TypeError,OSError) as error:
        print(f"scalar case preparation error: {error}",file=sys.stderr);sys.exit(2)
