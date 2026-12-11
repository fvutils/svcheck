"""A config's `options` table sets a rule file's file-level options (P1-20).

A rule file's top-level `options:` are shared by its rules; `options` in the
config (or in an override) sets them for every rule that has them, and
`rule.<name>` still sets one rule's.
"""

import subprocess

from svcheck import native_path

RULES = """\
sv-rules:
  version: 1
  options:
    min: { type: int, default: 3, help: shortest name }
  rules:
    - id: ACME010
      name: short-module
      tier: suspicious
      summary: A module name is short
      message: "module ${node.header.name.text}"
      match: { kind: ModuleDeclaration }
      where: node.header.name.text.size() < options.min
    - id: ACME011
      name: short-package
      tier: suspicious
      summary: A package name is short
      message: "package ${node.header.name.text}"
      match: { kind: PackageDeclaration }
      where: node.header.name.text.size() < options.min
"""

SV = "module abcd{0}; endmodule\npackage efgh{0}; endpackage\n"


def lint(tmp_path, cfg):
    (tmp_path / "r.yaml").write_text(RULES)
    (tmp_path / "svcheck.toml").write_text('rules = ["r.yaml"]\nselect = ["ACME"]\n' + cfg)
    (tmp_path / "sub").mkdir(exist_ok=True)
    (tmp_path / "a.sv").write_text(SV.format(""))
    (tmp_path / "sub" / "b.sv").write_text(SV.format("1"))
    r = subprocess.run([native_path(), "a.sv", "sub/b.sv"],
                       cwd=tmp_path, capture_output=True, text=True, timeout=120)
    found = sorted(line for line in r.stdout.splitlines() if "[ACME01" in line)
    return r, found


def test_default_file_option(tmp_path):
    _, found = lint(tmp_path, "")
    assert found == []


def test_config_sets_file_option_for_every_rule(tmp_path):
    _, found = lint(tmp_path, "[options]\nmin = 5\n")
    assert len(found) == 2 and all(f.startswith("a.sv") for f in found), found
    _, found = lint(tmp_path, "[options]\nmin = 6\n")
    assert len(found) == 4, found


def test_rule_table_wins_over_options(tmp_path):
    _, found = lint(tmp_path, "[options]\nmin = 6\n[rule.ACME011]\nmin = 2\n")
    assert len(found) == 2 and all("ACME010" in f for f in found), found


def test_override_sets_file_option(tmp_path):
    _, found = lint(tmp_path, '[[overrides]]\nfiles = ["sub/*.sv"]\noptions = { min = 6 }\n')
    assert len(found) == 2 and all(f.startswith("sub/") for f in found), found


def test_unknown_file_option(tmp_path):
    r, _ = lint(tmp_path, "[options]\nmni = 5\n")
    assert r.returncode != 0
    assert "not a file option" in r.stderr and "did you mean 'min'" in r.stderr, r.stderr
