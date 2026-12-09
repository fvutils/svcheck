"""A methodology module end to end (svcheck-plan P2.7a; tests/meth/toy/Toy.cpp):
the toy module, switched on by SVCHECK_TEST_MODULES=toy, detects toy_pkg,
extracts Connection facets a rule matches, and adds the CEL function
`toy_tag`. `--explain` names the modules a rule needs; a rule whose module
is absent from the design is reported not run; a module no selected rule
needs is not extracted.
"""
import json
import os
import subprocess

import pytest

from svcheck import native_path

TOY = """\
package toy_pkg;
  function automatic void toy_connect(string a, string b); endfunction
  class toy_comp;
    virtual function void build(); endfunction
  endclass
  class my_comp extends toy_comp;
    function void build();
      toy_connect("a.out", "b.in");
      toy_connect("b.out", "self_loop");
    endfunction
  endclass
endpackage
"""

RULES = """\
sv-rules:
  version: 1
  rules:
    - id: TOY001
      name: toy-self-loop
      tier: suspicious
      summary: A toy connection to self_loop
      message: "connection ${node.source} -> ${node.target} (${toy_tag(node.target)})"
      match: { kind: Connection }
      where: node.target == "self_loop" && toy_tag("x") == "toy:x"
    - id: TOY002
      name: plain
      tier: suspicious
      summary: a class
      message: "class ${node.name}"
      match: { kind: Class }
      where: node.name == "my_comp"
"""


@pytest.fixture
def tb(tmp_path):
    (tmp_path / "toy.sv").write_text(TOY)
    (tmp_path / "other.sv").write_text(TOY.replace("toy_pkg", "other_pkg"))
    (tmp_path / "r.yaml").write_text(RULES)
    return tmp_path


def svcheck(cwd, *args, toy=True):
    env = dict(os.environ)
    env.pop("SVCHECK_TEST_MODULES", None)
    if toy:
        env["SVCHECK_TEST_MODULES"] = "toy"
    return subprocess.run([native_path()] + list(args), cwd=cwd, env=env,
                          capture_output=True, text=True, timeout=120)


def test_a_rule_matches_the_modules_facets(tb):
    r = svcheck(tb, "toy.sv", "--rules", "r.yaml")
    assert r.returncode == 1, r.stderr
    assert r.stdout.splitlines() == [
        "toy.sv:6:9: warning: class my_comp [TOY002]",
        "toy.sv:9:7: warning: connection b.out -> self_loop (toy:self_loop) [TOY001]",
    ]


def test_explain_names_the_modules_a_rule_needs(tb):
    r = svcheck(tb, "--rules", "r.yaml", "--explain", "TOY001")
    assert r.returncode == 0, r.stderr
    assert ("  needs:     every methodology, toy (its facets are extracted only"
            " for this rule)") in r.stdout.splitlines()
    r = svcheck(tb, "--rules", "r.yaml", "--explain", "TOY002")
    assert r.returncode == 0, r.stderr
    assert "needs:" not in r.stdout


def test_a_rule_whose_module_is_absent_is_not_run(tb):
    r = svcheck(tb, "other.sv", "--rules", "r.yaml")
    assert r.returncode == 1, r.stderr
    assert r.stdout.splitlines() == [
        "svcheck: info: rule TOY001 (toy-self-loop) not run: it needs methodology 'toy',"
        " not found in this design [SVCHK231]",
        "other.sv:6:9: warning: class my_comp [TOY002]",
    ]


def test_the_modules_function_is_unknown_without_the_module(tb):
    r = svcheck(tb, "toy.sv", "--rules", "r.yaml", toy=False)
    assert r.returncode == 2
    assert "undeclared reference to function 'toy_tag'" in r.stderr


def test_a_module_no_selected_rule_needs_is_not_extracted(tb):
    r = svcheck(tb, "toy.sv", "--rules", "r.yaml", "--stats", "--format", "json")
    assert json.loads(r.stdout)["stats"]["extracted"] == ["toy"]
    r = svcheck(tb, "toy.sv", "--rules", "r.yaml", "--ignore", "TOY001",
                "--stats", "--format", "json")
    out = json.loads(r.stdout)
    assert out["stats"]["extracted"] == []
    assert [f["code"] for f in out["findings"]] == ["TOY002"]


TAG_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: TOY003
      name: toy-tag
      tier: suspicious
      summary: a toy tag
      message: "tag ${node.label} key ${node.key}"
      match: { kind: ToyTag }
      where: node.label.startsWith("tag:") && node.key == node.label
"""


def test_a_rule_matches_the_modules_own_kind(tb):
    # ToyTag derives from facet::FacetNode: `label` is its own, `key` inherited
    (tb / "t.yaml").write_text(TAG_RULES)
    r = svcheck(tb, "toy.sv", "--rules", "t.yaml")
    assert r.returncode == 1, r.stderr
    assert r.stdout.splitlines() == ["toy.sv:6:9: warning: tag tag:my_comp key tag:my_comp [TOY003]"]
