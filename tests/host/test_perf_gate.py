"""The performance gate's checks (scripts/perf_gate.py, svcheck-plan P2.10) and
its baseline, tests/corpora/perf-baseline.json. The gate itself runs in CI.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "scripts"))

import perf_gate  # noqa: E402

BASE = {"ratio_margin": 0.25, "ceiling_factor": 4.0}
ENTRY = {"ratio": 1.5, "total_s": 1.0}


def stats(own, slang, total):
    return {"lower_s": own / 4, "classify_s": own / 4, "index_s": own / 4, "rules_s": own / 4,
            "parse_s": slang / 2, "elaborate_s": slang / 2, "total_s": total}


def test_within_margins_passes():
    assert perf_gate.check(BASE, ENTRY, stats(own=0.6, slang=0.4, total=1.2)) == []


def test_slow_machine_passes():
    # Every phase three times slower: the ratio holds, the total is under the ceiling.
    assert perf_gate.check(BASE, ENTRY, stats(own=1.8, slang=1.2, total=3.0)) == []


def test_svcheck_share_grows_fails():
    fails = perf_gate.check(BASE, ENTRY, stats(own=0.8, slang=0.4, total=1.2))
    assert len(fails) == 1 and fails[0].startswith("ratio 2.00 > 1.88")


def test_total_over_ceiling_fails():
    fails = perf_gate.check(BASE, ENTRY, stats(own=3.0, slang=2.0, total=5.0))
    assert len(fails) == 1 and fails[0].startswith("total 5.00 s > 4.00 s")


def test_baseline_names_known_corpora():
    with open(perf_gate.BASELINE) as f:
        base = json.load(f)
    assert base["ratio_margin"] > 0 and base["ceiling_factor"] > 1
    known = {c["name"] for c in perf_gate.registry.load()}
    assert set(base["corpora"]) <= known
    assert "opentitan-uart" in base["corpora"]  # the one CI has
