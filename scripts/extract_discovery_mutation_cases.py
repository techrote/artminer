#!/usr/bin/env python3
"""Extract parameter replay cases for diagnosis; does not accept/repair archives."""
import argparse
import importlib.util
import json
from pathlib import Path
import sys

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("manifest",type=Path)
    ap.add_argument("output",type=Path)
    args=ap.parse_args()
    spec=importlib.util.spec_from_file_location("review",Path(__file__).with_name("review_discovery_campaigns.py"))
    review=importlib.util.module_from_spec(spec); spec.loader.exec_module(review)
    manifest=review.manifest_file(args.manifest)
    checkpoint=args.manifest.with_name(args.manifest.name+".checkpoint")
    # Reuse the independently qualified checksum/schema audit, then preserve
    # embedded recipe and AML fields for a separate frozen-library comparison.
    rows=review.checkpoint_file(checkpoint,manifest)
    t=review.Tokens(review.read(checkpoint))
    recipes=[];lineages=[]
    while True:
        token=t.take()
        if token=="recipe":recipes.append(t.take())
        elif token=="lineage":lineages.append(t.take())
        elif token=="checksum":t.take();t.done();break
    review.check(len(recipes)==len(rows)==len(lineages),"embedded field count mismatch")
    args.output.mkdir(parents=True,exist_ok=False)
    cases=[]
    for row,recipe,lineage in zip(rows,recipes,lineages):
        name=f"candidate-{row['index']:04d}.amr"
        (args.output/name).write_text(recipe,encoding="utf-8",newline="\n")
        if row["operation"]=="founder":continue
        review.check(row["operation"]=="parameters" and len(row["parents"])==1 and lineage,"only recorded parameter operations supported")
        aml=f"candidate-{row['index']:04d}.aml"
        (args.output/aml).write_text(lineage,encoding="utf-8",newline="\n")
        cases.append(f'{row["index"]} "candidate-{row["parents"][0][0]:04d}.amr" "{name}" "{aml}"')
    header=f"ARTMINER_MUTATION_DIAGNOSTIC_1 {manifest['source']} {len(cases)}\n"
    (args.output/"cases.txt").write_text(header+"\n".join(cases)+"\n",encoding="utf-8",newline="\n")
    print(json.dumps({"diagnostic_cases":len(cases),"manifest":manifest["identity"],"source":manifest["source"],"output":str(args.output)}))
    return 0
if __name__=="__main__":
    try:sys.exit(main())
    except (ValueError,OSError) as e:print(f"diagnostic extraction error: {e}",file=sys.stderr);sys.exit(2)
