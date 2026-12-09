# UVM facet oracle

sphinx-systemverilog extracts the same UVM structure svcheck's UVM module
does (components, instance tree, config_db, overrides, sequences). Its
records for its own fixtures are the oracle svcheck's facets are compared
against.

- `sv/`: sphinx-systemverilog's `tests/fixtures/uvm_stub/` (a mini-UVM in
  package `mini_uvm_pkg`) and `tests/fixtures/uvm_tb/`, unchanged
  (Apache-2.0, fvutils).
- `expected/<tb>.json`: its `uvm.*` records for `sv/<tb>.sv` compiled with
  the stub (`real_uvm_tb.sv` is left out: it needs real UVM).
- `gen_oracle.py`: regenerates `expected/`; see its docstring.

Taken from sphinx-systemverilog commit 72037d7.
