"""Regenerate expected/*.json: sphinx-systemverilog's `uvm.*` records for each
testbench in sv/, the oracle svcheck's UVM facets are diffed against
(svcheck-plan P2.7b).

sv/ is a copy of sphinx-systemverilog's tests/fixtures/uvm_stub/ (the mini-UVM
stub) and tests/fixtures/uvm_tb/. To refresh both, from a sphinx-systemverilog
checkout with its packages/ fetched:

    cp $SS/tests/fixtures/uvm_stub/* $SS/tests/fixtures/uvm_tb/*.sv sv/
    PYTHONPATH=$SS/src $SS/packages/python/bin/python gen_oracle.py $SS

and record the sphinx-systemverilog commit in README.md.
"""
import json
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent

#: Testbench files compiled with the one named (besides the stub).
EXTRA = {"stitch_vip_tb.sv": ["stitch_vip.sv"]}


def main(ss: Path) -> None:
    sys.path.insert(0, str(ss))
    from tests.conftest import uvm_stub_index, UVM_TB
    from sphinx_systemverilog.frontend import uvm as fu

    out = HERE / "expected"
    out.mkdir(exist_ok=True)
    for f in sorted(UVM_TB.glob("*_tb.sv")):
        if f.name == "real_uvm_tb.sv":  # needs real UVM, not the stub
            continue
        idx = uvm_stub_index(*EXTRA.get(f.name, []), f.name)
        recs = fu.records(fu.views(idx.uvm_provider), lambda *a, **k: None)
        (out / (f.stem + ".json")).write_text(
            json.dumps(recs, indent=1, sort_keys=True, default=str) + "\n")
        print(f.name, len(recs))


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve())
