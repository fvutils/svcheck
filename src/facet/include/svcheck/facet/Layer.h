/*
 * Layer.h -- the svcheck::facet schema layer (svcheck-methodology-api §3),
 * for the host to install after the model and syntax layers.
 */
#pragma once
#include "schema/Reflect.h"

namespace svcheck {
namespace facet {

/** The generated facet schema (its own kinds and indexes, 1..N). */
const ast::reflect::Schema &facetSchema();

/** A facet node, as its root interface IFacetNode, as a Node of the layer's kinds. */
ast::reflect::Node classifyFacet(void *root);

} // namespace facet
} // namespace svcheck
