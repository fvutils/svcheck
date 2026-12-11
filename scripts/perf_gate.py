#!/usr/bin/env python3
"""Fails when svcheck slows down on a corpus (svcheck-plan P2.10).

    scripts/perf_gate.py [--svcheck BIN] [--runs N] [--update] [CORPUS ...]

Runs each corpus as scripts/measure.py does (the spike rules and the UVM pack,
`--stats`, each phase the minimum of N runs) and compares it with its entry in
tests/corpora/perf-baseline.json (default: every corpus listed there that is
present). Two checks, so that a slow CI runner does not fail it:

- **ratio**: svcheck's own phases against slang's,
  (lower + classify + index + rules) / (parse + elaborate). A slower machine
  slows both sides, so the ratio moves only when svcheck's share does. Fails
  above the baseline's ratio × (1 + `ratio_margin`).
- **ceiling**: the total time, against the baseline's total × `ceiling_factor`:
  loose, for a slowdown that hits slang's phases too.

`--update` measures and writes the listed corpora's baselines (the margins stay).
"""
import argparse
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import measure  # noqa: E402
from measure import registry  # noqa: E402

BASELINE = os.path.join(registry.ROOT, "tests", "corpora", "perf-baseline.json")
OWN = ["lower_s", "classify_s", "index_s", "rules_s"]
SLANG = ["parse_s", "elaborate_s"]


def ratio(stats):
    return sum(stats[k] for k in OWN) / sum(stats[k] for k in SLANG)


def check(base, entry, stats):
    """The failures of one corpus's stats against its baseline entry, as strings."""
    fails = []
    r, limit = ratio(stats), entry["ratio"] * (1.0 + base["ratio_margin"])
    if r > limit:
        fails.append("ratio %.2f > %.2f (baseline %.2f)" % (r, limit, entry["ratio"]))
    ceiling = entry["total_s"] * base["ceiling_factor"]
    if stats["total_s"] > ceiling:
        fails.append("total %.2f s > %.2f s (baseline %.2f s)" % (stats["total_s"], ceiling, entry["total_s"]))
    return fails


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--svcheck", default=os.path.join(registry.ROOT, "python", "svcheck", "bin", "svcheck"))
    ap.add_argument("--runs", type=int, default=3)
    ap.add_argument("--baseline", default=BASELINE)
    ap.add_argument("--update", action="store_true")
    ap.add_argument("corpora", nargs="*")
    args = ap.parse_args()

    with open(args.baseline) as f:
        base = json.load(f)
    names = args.corpora or [c["name"] for c in registry.load(list(base["corpora"])) if c["present"]]
    if not names:
        sys.exit("no corpus of %s is present" % args.baseline)

    failed = False
    print("| Corpus | Ratio | Baseline | Total (s) | Ceiling (s) | Result |")
    print("|---|---|---|---|---|---|")
    for c in names:
        stats = measure.best(args.svcheck, args.runs, c, measure.SPIKE)["stats"]
        if args.update:
            base["corpora"][c] = {"ratio": round(ratio(stats), 3), "total_s": round(stats["total_s"], 3)}
        entry = base["corpora"].get(c)
        if entry is None:
            sys.exit("%s has no baseline: run with --update" % c)
        fails = check(base, entry, stats)
        failed = failed or bool(fails)
        print("| %s | %.2f | %.2f | %.2f | %.2f | %s |" % (
            c, ratio(stats), entry["ratio"], stats["total_s"],
            entry["total_s"] * base["ceiling_factor"], "; ".join(fails) or "ok"))
    if args.update:
        with open(args.baseline, "w") as f:
            json.dump(base, f, indent=2, sort_keys=True)
            f.write("\n")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
