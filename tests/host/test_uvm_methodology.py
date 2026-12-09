"""The UVM methodology module (svcheck-plan P2.7b; src/meth/uvm/Uvm.cpp):
always registered, it applies to a design that has the package uvm_pkg.
A rule matching one of its kinds (ConfigSet, ...) makes it extracted; a
design without uvm_pkg reports such a rule not run; a run whose rules need
no UVM kind does not extract it.
"""
import json
import os
import subprocess

import pytest

from svcheck import native_path

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
UVM = os.path.join(ROOT, "packages", "uvm-core", "src")

TB = """\
package tb_pkg;
  import uvm_pkg::*;
  class my_test extends uvm_test;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
endpackage
"""

PLAIN = """\
package plain_pkg;
  class my_test;
  endclass
endpackage
"""

RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT001
      name: config-set
      tier: suspicious
      summary: a config_db set
      message: "set ${node.field}"
      match: { kind: ConfigSet }
    - id: UVMT002
      name: plain
      tier: suspicious
      summary: a class
      message: "class ${node.name}"
      match: { kind: Class }
      where: node.name == "my_test"
"""


@pytest.fixture
def tb(tmp_path):
    (tmp_path / "tb.sv").write_text(TB)
    (tmp_path / "plain.sv").write_text(PLAIN)
    (tmp_path / "r.yaml").write_text(RULES)
    return tmp_path


def svcheck(cwd, *args):
    env = dict(os.environ)
    env.pop("SVCHECK_TEST_MODULES", None)
    return subprocess.run([native_path()] + list(args), cwd=cwd, env=env,
                          capture_output=True, text=True, timeout=120)


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_the_module_is_extracted_when_the_design_has_uvm_pkg(tb):
    uvm = ["+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv"]
    r = svcheck(tb, *uvm, "--rules", "r.yaml", "--stats", "--format", "json")
    out = json.loads(r.stdout)
    assert out["stats"]["extracted"] == ["uvm"], r.stderr
    assert [f["code"] for f in out["findings"]] == ["UVMT002"]
    r = svcheck(tb, *uvm, "--rules", "r.yaml", "--ignore", "UVMT001",
                "--stats", "--format", "json")
    assert json.loads(r.stdout)["stats"]["extracted"] == []


def test_a_uvm_rule_is_not_run_without_uvm_pkg(tb):
    r = svcheck(tb, "plain.sv", "--rules", "r.yaml")
    assert r.returncode == 1, r.stderr
    assert r.stdout.splitlines() == [
        "svcheck: info: rule UVMT001 (config-set) not run: it needs methodology 'uvm',"
        " not found in this design [SVCHK231]",
        "plain.sv:2:9: warning: class my_test [UVMT002]",
    ]


def test_explain_names_the_uvm_module(tb):
    r = svcheck(tb, "--rules", "r.yaml", "--explain", "UVMT001")
    assert ("  needs:     uvm (its facets are extracted only for this rule)"
            in r.stdout.splitlines()), r.stdout + r.stderr
