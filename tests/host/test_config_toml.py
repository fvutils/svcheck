"""The configuration in TOML (svcheck-plan P2.9): `--config FILE.toml` reads
the same keys as the YAML form, at the file's top level, or under
`[tool.svcheck]` in a pyproject.toml.
"""
import json
import subprocess

import pytest

from svcheck import native_path

YAML = """\
svcheck:
  profile: recommended
  select: [SVCHK-UVM011, SVCHK-UVM040]
  ignore: [SVCHK-UVM040]
  severity:
    SVCHK-UVM011: error
  overrides:
    - files: ['env/*.sv']
      ignore: [SVCHK-UVM011]
  contexts:
    - files: ['tb/*.sv']
      context: tb
"""

TOML = """\
profile = "recommended"
select = ["SVCHK-UVM011", "SVCHK-UVM040"]
ignore = ["SVCHK-UVM040"]

[severity]
SVCHK-UVM011 = "error"

[[overrides]]
files = ["env/*.sv"]
ignore = ["SVCHK-UVM011"]

[[contexts]]
files = ["tb/*.sv"]
context = "tb"
"""


def svcheck(cwd, *args):
    return subprocess.run([native_path()] + list(args), cwd=cwd, capture_output=True,
                          text=True, timeout=120)


def show(cwd, cfg):
    r = svcheck(cwd, "--config", cfg, "--show-config")
    assert r.returncode == 0, r.stderr
    return json.loads(r.stdout)


def test_toml_selects_as_yaml(tmp_path):
    (tmp_path / "c.yaml").write_text(YAML)
    (tmp_path / "c.toml").write_text(TOML)
    y = show(tmp_path, "c.yaml")
    assert y["ok"] and "SVCHK-UVM011" in y["groups"][0]["explicit"]
    assert show(tmp_path, "c.toml") == y


def test_pyproject_tool_table(tmp_path):
    (tmp_path / "c.yaml").write_text(YAML)
    (tmp_path / "pyproject.toml").write_text(
        "[project]\nname = 'x'\n\n"
        + TOML.replace("profile =", "[tool.svcheck]\nprofile =", 1)
        .replace("[severity]", "[tool.svcheck.severity]")
        .replace("[[overrides]]", "[[tool.svcheck.overrides]]")
        .replace("[[contexts]]", "[[tool.svcheck.contexts]]"))
    assert show(tmp_path, "pyproject.toml") == show(tmp_path, "c.yaml")


@pytest.mark.parametrize("name,text,err", [
    ("bad.toml", "a = [1,\n", "bad.toml:1:"),
    ("u.toml", "bogus = 1\n", "u.toml: svcheck.bogus: unknown key"),
    ("pyproject.toml", "[tool.other]\nx = 1\n", "pyproject.toml: no [tool.svcheck] table"),
])
def test_toml_errors(tmp_path, name, text, err):
    (tmp_path / name).write_text(text)
    r = svcheck(tmp_path, "--config", name, "--show-config")
    assert r.returncode == 2 and err in r.stderr, r.stderr
