Methodology facets
==================

The core facet kinds: what a rule reads when it matches a facet kind
(``match: { kind: Connection }``) rather than a model kind. A methodology
module (UVM, FW-HDL) extracts them from the model after lowering: the
component tree a testbench builds in code (``ComponentType``,
``Instance``), the endpoints it wires (``Connection``) and where the tree
meets RTL (``Binding``). Each module's facets are under one ``FacetSet``;
every class derives from ``FacetNode``. The page is generated from
``src/facet/ast/facet.yaml``; how to read an entry is on :doc:`index`.

A rule that matches a facet kind needs a methodology module: ``--explain``
names it, and the rule is reported **not run** when no module finds its
methodology in the design. A field typed as a model class (``sem::Decl``)
refers into the model; it is never a child, so a rule walking a facet does
not descend into the design.

.. astb:model:: facet
   :group: facet
