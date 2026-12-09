"""svcheck's UVM facets against sphinx-systemverilog's records (the oracle).

The fixtures and the oracle's records are in tests/meth/uvm_oracle (see its
README.md). Each testbench is compiled with `--dump-facets`; the facets and
the records are reduced to sets of tuples per kind and compared.
"""

import glob
import json
import os
import re
import subprocess

import pytest

from svcheck import native_path

ORACLE = os.path.join(os.path.dirname(__file__), "..", "meth", "uvm_oracle")
SV = os.path.join(ORACLE, "sv")
EXPECTED = os.path.join(ORACLE, "expected")

# Extra files a testbench compiles with, beside the stub.
EXTRA = {"stitch_vip_tb": ["stitch_vip.sv"]}

# Known mismatches: (tb, kind) -> reason; each is an outline part 2.7b.6d...
_MODULE_OWNER = "a call in a module has no owner (2.7b.6d)"
_NEW = "a component made with new is not a child (2.7b.6e)"
KNOWN = {
    ("bridge_tb", "config"): _MODULE_OWNER,
    ("bridge_typedef_tb", "config"): _MODULE_OWNER,
    ("config_tb", "config"): _MODULE_OWNER,
    ("stitch_tb", "override"): _MODULE_OWNER,
    ("basic_tb", "child"): _NEW,
    ("big_tb", "child"): _NEW,
    ("stitch_tb", "child"):
        "creates in a helper function of build_phase are missed (2.7b.6f)",
    ("dup_names_tb", "child"):
        "creates in classes no test reaches are not recorded (2.7b.6g)",
    ("missing_dep_tb", "root"): "no facets when the compilation has errors"
                                " (2.7b.6h)",
    ("missing_dep_tb", "type"): "no facets when the compilation has errors"
                                " (2.7b.6h)",
    ("missing_dep_tb", "child"): "no facets when the compilation has errors"
                                 " (2.7b.6h)",
}

KINDS = ["root", "type", "child", "config", "override"]

# The oracle's tier for each of svcheck's roles that it names differently.
TIER = {"scoreboard": "analysis", "subscriber": "analysis"}


def _short(name):
    return name.split("::")[-1] if name else name


def _target(ref):
    return (ref or {}).get("target", "").replace("mini_uvm_pkg::", "uvm_pkg::")


def oracle(tb):
    with open(os.path.join(EXPECTED, tb + ".json")) as f:
        records = json.load(f)
    out = {k: set() for k in KINDS}
    for r in records:
        kind = r["r"]
        if kind == "uvm.root":
            out["root"].add(_target(r["root"]))
        elif kind == "uvm.type" and r.get("tier"):
            out["type"].add((_target(r["type"]), r["tier"]))
        elif kind == "uvm.child":
            out["child"].add((r["owner"]["name"], r.get("inst_name", "?"),
                              r["type"]["name"]))
        elif kind == "uvm.config":
            out["config"].add((r["action"], r["owner"]["name"], r["cntxt"],
                               r["scope"], r.get("field", ""), r["type"]))
        elif kind == "uvm.override":
            out["override"].add((r["owner"]["name"],
                                 r["original"]["name"],
                                 r["replacement"]["name"]))
    return out


def facets(tb, tmp):
    lib = tmp / "lib"
    lib.mkdir()
    files = ["lib/mini_uvm.sv"]
    for name in ["mini_uvm.sv", "mini_uvm.svh"]:
        _copy(name, lib / name)
    for name in EXTRA.get(tb, []) + [tb + ".sv"]:
        _copy(name, tmp / name)
        files.append(name)
    env = dict(os.environ)
    env.pop("SVCHECK_TEST_MODULES", None)
    r = subprocess.run([native_path(), "+incdir+lib"] + files
                       + ["--dump-facets"], cwd=tmp, env=env,
                       capture_output=True, text=True, timeout=120)
    out = {k: set() for k in KINDS}
    if not r.stdout:
        return out          # no facets: the compilation has errors
    mods = [m for m in json.loads(r.stdout)["modules"] if m["name"] == "uvm"]
    if not mods:
        return out
    fs = mods[0]["facets"]
    for t in fs["types"]:
        for role in t["roles"]:
            out["type"].add((t["cls"], TIER.get(role, role)))
    for root in fs["roots"]:
        out["root"].add(root["top"])
        type_of = {i["path"]: _short(i["type"][len("type:"):])
                   for i in root["instances"]}
        for i in root["instances"]:
            if i["parent"] is None:
                continue
            parent = i["path"].rsplit(".", 1)[0]
            out["child"].add((type_of[parent], i["name"] or "?",
                              _short(i["requested"])))
    for n in fs["nodes"]:
        if n["class"] in ("ConfigSet", "ConfigGet"):
            action = "set" if n["class"] == "ConfigSet" else "get"
            out["config"].add((action, _short(n["owner"]), n["cntxt"],
                               n["instName"], n["field"],
                               _short(n["valueType"])))
        elif n["class"] == "FactoryOverride":
            out["override"].add((_short(n["owner"]), n["originalName"],
                                 n["replacementName"]))
    return out


def _copy(name, dst):
    with open(os.path.join(SV, name)) as f:
        text = f.read()
    dst.write_text(re.sub(r"\bmini_uvm_pkg\b", "uvm_pkg", text))


TBS = sorted(os.path.basename(p)[:-len(".json")]
             for p in glob.glob(os.path.join(EXPECTED, "*.json")))


def chains(tb):
    """Each class's base chain (short names), from the oracle's type records."""
    with open(os.path.join(EXPECTED, tb + ".json")) as f:
        return {r["type"]["name"]: r.get("chain", [])
                for r in json.load(f) if r["r"] == "uvm.type"}


def diff(tb, tmp):
    want, got = oracle(tb), facets(tb, tmp)
    # The oracle names the class whose code creates a child; svcheck the
    # instance's type, which may inherit that code from a base class.
    chain = chains(tb)
    child = set()
    for owner, name, typ in got["child"]:
        for base in chain.get(owner, [owner]) or [owner]:
            if (base, name, typ) in want["child"]:
                owner = base
                break
        child.add((owner, name, typ))
    got["child"] = child
    return {k: (sorted(want[k] - got[k]), sorted(got[k] - want[k]))
            for k in KINDS}


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("tb", TBS)
def test_facets_match_the_oracle(tb, kind, tmp_path, request):
    if (tb, kind) in KNOWN:
        request.applymarker(pytest.mark.xfail(reason=KNOWN[(tb, kind)],
                                              strict=True))
    missing, extra = diff(tb, tmp_path)[kind]
    if kind == "root":
        # svcheck makes a root for every test class (each can be run with
        # +UVM_TESTNAME); the oracle only for the one run_test names.
        extra = []
    assert (missing, extra) == ([], []), \
        "missing (oracle only): %s\nextra (svcheck only): %s" % (missing,
                                                                extra)
