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


AGENT_TB = """\
package tb_pkg;
  import uvm_pkg::*;
  class my_item extends uvm_sequence_item;
    function new(string name = "my_item"); super.new(name); endfunction
  endclass
  class my_driver extends uvm_driver #(my_item);
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class my_monitor extends uvm_monitor;
    uvm_analysis_port #(my_item) ap;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class base_sb extends uvm_scoreboard;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class my_sb extends base_sb;
    uvm_analysis_imp #(my_item, my_sb) imp;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void write(my_item t); endfunction
  endclass
endpackage
"""

COMPONENT_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT003
      name: component
      tier: suspicious
      summary: a component type
      message: "component ${node.cls.name} roles=${node.roles}"
      match: { kind: ComponentType }
    - id: UVMT004
      name: endpoint
      tier: suspicious
      summary: an endpoint
      message: "endpoint ${node.member.name} link=${node.link}"
      match: { kind: EndpointDecl }
"""


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_component_types_have_roles_and_endpoints(tmp_path):
    (tmp_path / "tb.sv").write_text(AGENT_TB)
    (tmp_path / "r.yaml").write_text(COMPONENT_RULES)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--rules", "r.yaml", "--format", "json")
    msgs = sorted(f["message"] for f in json.loads(r.stdout)["findings"])
    assert msgs == [
        "component base_sb roles=scoreboard",
        "component my_driver roles=driver",
        "component my_monitor roles=monitor",
        "component my_sb roles=scoreboard",
        "endpoint ap link=analysis",
        "endpoint imp link=analysis",
    ], r.stderr



ROLE_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT005
      name: class-role
      tier: suspicious
      summary: a class with a role
      message: "class ${node.name} roles=${roles(node)}"
      match: { kind: Class }
      where: "!node.inLibrary && roles(node).size() > 0"
"""


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_roles_of_a_class_come_from_the_module(tmp_path):
    # `roles` is core: a rule calling it has every module's facets extracted.
    (tmp_path / "tb.sv").write_text(AGENT_TB)
    (tmp_path / "r.yaml").write_text(ROLE_RULES)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--rules", "r.yaml", "--format", "json")
    msgs = sorted(f["message"] for f in json.loads(r.stdout)["findings"])
    assert msgs == [
        "class base_sb roles=scoreboard",
        "class my_driver roles=driver",
        "class my_monitor roles=monitor",
        "class my_sb roles=scoreboard",
    ], r.stderr


TREE_TB = """\
`include "uvm_macros.svh"
package tb_pkg;
  import uvm_pkg::*;
  class my_driver extends uvm_driver;
    `uvm_component_utils(my_driver)
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class my_agent extends uvm_agent;
    `uvm_component_utils(my_agent)
    my_driver drv;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      drv = my_driver::type_id::create("drv", this);
    endfunction
  endclass
  class my_env extends uvm_env;
    `uvm_component_utils(my_env)
    my_agent agt[2];
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      foreach (agt[i]) agt[i] = my_agent::type_id::create($sformatf("agt%0d", i), this);
    endfunction
  endclass
  class base_test extends uvm_test;
    `uvm_component_utils(base_test)
    my_env env;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      env = my_env::type_id::create("env", this);
    endfunction
  endclass
  class smoke_test extends base_test;
    `uvm_component_utils(smoke_test)
    my_agent extra;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      extra = my_agent::type_id::create("extra", this);
    endfunction
  endclass
endpackage
"""

INSTANCE_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT005
      name: instance
      tier: suspicious
      summary: an instance
      message: "${node.path} ${node.type.cls.name} n=${node.multiplicity}"
      match: { kind: Instance }
"""


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_create_calls_form_an_instance_tree_per_test(tmp_path):
    (tmp_path / "tb.sv").write_text(TREE_TB)
    (tmp_path / "r.yaml").write_text(INSTANCE_RULES)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--rules", "r.yaml", "--format", "json")
    msgs = sorted(f["message"] for f in json.loads(r.stdout)["findings"])
    # One root per test class; a name computed at run time is `*`, its count -1.
    assert msgs == sorted([
        "uvm_test_top base_test n=1",
        "uvm_test_top.env my_env n=1",
        "uvm_test_top.env.* my_agent n=-1",
        "uvm_test_top.env.*.drv my_driver n=1",
        "uvm_test_top smoke_test n=1",
        "uvm_test_top.env my_env n=1",
        "uvm_test_top.env.* my_agent n=-1",
        "uvm_test_top.env.*.drv my_driver n=1",
        "uvm_test_top.extra my_agent n=1",
        "uvm_test_top.extra.drv my_driver n=1",
    ]), r.stderr


CONFIG_TB = """\
`include "uvm_macros.svh"
package tb_pkg;
  import uvm_pkg::*;
  class my_driver extends uvm_driver;
    `uvm_component_utils(my_driver)
    int n;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    task run_phase(uvm_phase phase);
      if (!uvm_config_db#(int)::get(this, "", "n", n)) `uvm_fatal("CFG", "no n")
    endtask
  endclass
  class my_test extends uvm_test;
    `uvm_component_utils(my_test)
    my_driver drv;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      string f = "m";
      drv = my_driver::type_id::create("drv", this);
      uvm_config_db#(int)::set(this, "drv", "n", 3);
      uvm_config_db#(int)::set(this, get_name(), f, 4);
    endfunction
  endclass
endpackage
interface bus_if; endinterface
module top;
  import uvm_pkg::*;
  bus_if vif();
  initial begin
    uvm_config_db#(virtual bus_if)::set(null, "*", "vif", vif);
    run_test();
  end
endmodule
"""

CONFIG_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT006
      name: set
      tier: suspicious
      summary: a config_db set
      message: "set ${node.cntxt}/${node.instName}/${node.field} ${node.valueType.name} in ${has(node.owner) ? node.owner.name : '-'}"
      match: { kind: ConfigSet }
    - id: UVMT007
      name: get
      tier: suspicious
      summary: a config_db get
      message: "get ${node.cntxt}/${node.instName}/${node.field} ${node.valueType.name} in ${node.owner.name}"
      match: { kind: ConfigGet }
"""


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_config_db_calls_are_facets(tmp_path):
    (tmp_path / "tb.sv").write_text(CONFIG_TB)
    (tmp_path / "r.yaml").write_text(CONFIG_RULES)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--rules", "r.yaml", "--format", "json")
    msgs = sorted(f["message"] for f in json.loads(r.stdout)["findings"])
    # A computed inst_name is `*`, a computed field empty; module code is owned by the module.
    assert msgs == sorted([
        "get this//n int in my_driver",
        "set this/drv/n int in my_test",
        "set this/*/ int in my_test",
        "set null/*/vif bus_if in top",
    ]), r.stderr



PAIR_TB = """\
`include "uvm_macros.svh"
package tb_pkg;
  import uvm_pkg::*;
  class my_driver extends uvm_driver;
    `uvm_component_utils(my_driver)
    int n, m;
    virtual bus_if vif;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    task run_phase(uvm_phase phase);
      void'(uvm_config_db#(int)::get(this, "", "n", n));
      void'(uvm_config_db#(int)::get(this, "", "missing", m));
      void'(uvm_config_db#(virtual bus_if)::get(this, "", "vif_0", vif));
    endtask
  endclass
  class my_test extends uvm_test;
    `uvm_component_utils(my_test)
    my_driver drv;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      drv = my_driver::type_id::create("drv", this);
      uvm_config_db#(int)::set(this, "drv", "n", 3);
      uvm_config_db#(int)::set(this, "drv", "unused", 4);
    endfunction
  endclass
endpackage
interface bus_if; endinterface
module top;
  import uvm_pkg::*;
  bus_if vif();
  initial begin
    uvm_config_db#(virtual bus_if)::set(null, "*", "vif_?", vif);
    run_test();
  end
endmodule
"""

PAIR_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT010
      name: get-pairs
      tier: suspicious
      summary: the sets a get could read
      message: "get ${node.field} <- ${config_sets(node).map(s, s.field).join(',')}"
      match: { kind: ConfigGet }
    - id: UVMT011
      name: orphan-get
      tier: suspicious
      summary: a get no set satisfies
      message: "orphan get ${node.field}"
      match: { kind: ConfigGet }
      where: config_sets(node).size() == 0
    - id: UVMT012
      name: orphan-set
      tier: suspicious
      summary: a set no get reads
      message: "orphan set ${node.field}"
      match: { kind: ConfigSet }
      where: config_gets(node).size() == 0
"""


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_config_sets_and_gets_pair_by_field_name(tmp_path):
    (tmp_path / "tb.sv").write_text(PAIR_TB)
    (tmp_path / "r.yaml").write_text(PAIR_RULES)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--rules", "r.yaml", "--format", "json")
    msgs = sorted(f["message"] for f in json.loads(r.stdout)["findings"])
    # `vif_?` is a glob the get's `vif_0` matches.
    assert msgs == sorted([
        "get n <- n",
        "get missing <- ",
        "get vif_0 <- vif_?",
        "orphan get missing",
        "orphan set unused",
    ]), r.stderr


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_dump_facets_prints_every_facet_as_json(tmp_path):
    (tmp_path / "tb.sv").write_text(CONFIG_TB)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--dump-facets")
    assert r.returncode == 0, r.stderr
    mods = json.loads(r.stdout)["modules"]
    assert [m["name"] for m in mods] == ["uvm"]
    fs = mods[0]["facets"]
    assert fs["class"] == "FacetSet" and fs["certainty"] == "Certain"
    # References print the target's name; owned nodes nest.
    assert sorted((t["cls"], t["roles"]) for t in fs["types"]) == [
        ("tb_pkg::my_driver", ["driver"]), ("tb_pkg::my_test", ["test"])]
    insts = fs["roots"][0]["instances"]
    assert [(i["path"], i["parent"], i["type"]) for i in insts] == [
        ("uvm_test_top", None, "type:tb_pkg::my_test"),
        ("uvm_test_top.drv", "uvm_test_top", "type:tb_pkg::my_driver")]
    sets = [(n["cntxt"], n["instName"], n["field"], n["owner"])
            for n in fs["nodes"] if n["class"] == "ConfigSet"]
    assert ("this", "drv", "n", "tb_pkg::my_test") in sets


OVERRIDE_TB = """\
`include "uvm_macros.svh"
package tb_pkg;
  import uvm_pkg::*;
  class my_seq extends uvm_sequence #(uvm_sequence_item);
    `uvm_object_utils(my_seq)
    function new(string name = "my_seq"); super.new(name); endfunction
  endclass
  class my_driver extends uvm_driver;
    `uvm_component_utils(my_driver)
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class my_driver2 extends my_driver;
    `uvm_component_utils(my_driver2)
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class my_env extends uvm_env;
    `uvm_component_utils(my_env)
    uvm_sequencer sqr;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
  endclass
  class my_test extends uvm_test;
    `uvm_component_utils(my_test)
    my_env env;
    function new(string name, uvm_component parent); super.new(name, parent); endfunction
    function void build_phase(uvm_phase phase);
      uvm_factory factory = uvm_factory::get();
      string s = "x";
      set_type_override_by_type(my_driver::get_type(), my_driver2::get_type());
      set_inst_override_by_type("env.*", my_driver::get_type(), my_driver2::type_id::get());
      set_type_override("my_driver", "my_driver2");
      set_inst_override(s, "my_driver", "my_driver2");
      my_driver::type_id::set_type_override(my_driver2::get_type());
      my_driver::type_id::set_inst_override(my_driver2::get_type(), "env.*", this);
      my_driver::type_id::set_inst_override(my_driver2::get_type(), "uvm_test_top.env.*");
      factory.set_type_override_by_name("a", "b");
      factory.set_inst_override_by_name("my_driver", "b", "uvm_test_top.x");
      factory.set_type_override_by_type(my_driver::get_type(), my_driver2::get_type());
      factory.set_inst_override_by_type(my_driver::get_type(), my_driver2::get_type(), "x.*");
    endfunction
    task run_phase(uvm_phase phase);
      my_seq seq = my_seq::type_id::create("seq");
      seq.start(env.sqr);
      seq.start(null);
    endtask
  endclass
endpackage
module top; import uvm_pkg::*; initial run_test(); endmodule
"""

OVERRIDE_RULES = """\
sv-rules:
  version: 1
  rules:
    - id: UVMT008
      name: override
      tier: suspicious
      summary: a factory override
      message: "${node.kind} ${has(node.original) ? node.original.name : '-'}/${node.originalName} -> ${has(node.replacement) ? node.replacement.name : '-'}/${node.replacementName} at '${node.instPattern}' ${node.cntxt} ${node.byName ? 'name' : 'type'} in ${node.owner.name}"
      match: { kind: FactoryOverride }
    - id: UVMT009
      name: start
      tier: suspicious
      summary: a sequence start
      message: "start ${node.sequence.name} on '${node.sequencer}' in ${node.owner.name}.${node.inPhase}"
      match: { kind: SequenceStart }
"""


@pytest.mark.skipif(not os.path.isfile(os.path.join(UVM, "uvm_pkg.sv")),
                    reason="UVM is not in packages/ (ivpm update)")
def test_overrides_and_sequence_starts_are_facets(tmp_path):
    (tmp_path / "tb.sv").write_text(OVERRIDE_TB)
    (tmp_path / "r.yaml").write_text(OVERRIDE_RULES)
    r = svcheck(tmp_path, "+incdir+" + UVM, os.path.join(UVM, "uvm_pkg.sv"), "tb.sv",
                "--rules", "r.yaml", "--format", "json")
    msgs = sorted(f["message"] for f in json.loads(r.stdout)["findings"])
    # Component inst paths are below `this`, factory ones full; a name that is
    # no user class leaves the class null; a computed path is `*`.
    assert msgs == sorted([
        "type my_driver/my_driver -> my_driver2/my_driver2 at ''  type in my_test",
        "inst my_driver/my_driver -> my_driver2/my_driver2 at 'env.*' this type in my_test",
        "type my_driver/my_driver -> my_driver2/my_driver2 at ''  name in my_test",
        "inst my_driver/my_driver -> my_driver2/my_driver2 at '*' this name in my_test",
        "type my_driver/my_driver -> my_driver2/my_driver2 at ''  type in my_test",
        "inst my_driver/my_driver -> my_driver2/my_driver2 at 'env.*' this type in my_test",
        "inst my_driver/my_driver -> my_driver2/my_driver2 at 'uvm_test_top.env.*' null type in my_test",
        "type -/a -> -/b at ''  name in my_test",
        "inst my_driver/my_driver -> -/b at 'uvm_test_top.x' null name in my_test",
        "type my_driver/my_driver -> my_driver2/my_driver2 at ''  type in my_test",
        "inst my_driver/my_driver -> my_driver2/my_driver2 at 'x.*' null type in my_test",
        "start my_seq on 'env.sqr' in my_test.run_phase",
        "start my_seq on 'null' in my_test.run_phase",
    ]), r.stderr
