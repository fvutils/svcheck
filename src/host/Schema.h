/*
 * Schema.h
 *
 * Copyright 2026 Matthew Ballance and Contributors
 *
 * Licensed under the Apache License, Version 2.0 (the "License"); you may
 * not use this file except in compliance with the License.
 * You may obtain a copy of the License at:
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 * The schema the SV host installs (svcheck-plan P1.3): one semantic layer,
 * then the syntax schema (Syntax.h).
 *
 * The engine reads one schema, so the layers are merged into one set of
 * tables: the semantic layer's classes keep their ids (1..N), and the syntax
 * schema's follow, its class, field, enum and struct indexes shifted past
 * the semantic layer's. A class name must be unique across both; install
 * fails if one is not.
 *
 * Further layers (methodology facets) follow the syntax schema, added with
 * addSchemaLayer() before install. Their generated getters report their own
 * class ids and enum/struct indexes, which the host shifts as it reads them;
 * a field naming another layer's class (gen-reflect `-refdir`, FieldInfo
 * `ref`) targets that layer's class in the merged tables, and its nodes are
 * classified by that layer.
 *
 * Which semantic layer:
 * - Model: the curated model (svcheck-design §3.6; src/ast, src/lower);
 * - None: the syntax schema alone.
 * (Q-SC5, decided at P1.8: the curated model. The accessor table over
 * slang's own AST that it was compared with is deleted.)
 */
#pragma once
#include <string>
#include "Reflect.h"

namespace svcheck {
namespace host {

namespace rf = svcheck::ast::reflect;

enum class SemanticLayer { None, Model };

/** "none", "model"; false for another name. */
bool semanticLayerOf(const std::string &name, SemanticLayer &layer);

/**
 * Installs the merged schema. Call once, before any rule is loaded
 * (Reflect.h install()); a later call does nothing. Aborts, naming the
 * class, when the two layers share a class name.
 */
void installSchema(SemanticLayer layer);

/**
 * A generated schema installed after the syntax schema. Its getters report
 * the layer's own kinds and indexes (gen-reflect output); `classify` turns
 * a node of this layer, as its root interface, into a Node of the layer's
 * own kinds, for fields of other layers that point into it (null: none do).
 */
struct SchemaLayer {
    const char          *ns;        // the C++ namespace, e.g. "svcheck::facet"
    const rf::Schema    *schema;
    rf::Node            (*classify)(void *root);
    const char          *module = nullptr;  // the methodology module's name, for its layer
};

/**
 * Adds `l` to the layers installSchema() merges, after the syntax schema,
 * the core facets (svcheck::facet, with the model) and earlier added layers. Call before installSchema(); `l` must outlive
 * the process.
 */
void addSchemaLayer(const SchemaLayer &l);

/** The layer installed; None before installSchema(). */
SemanticLayer installedLayer();

/** Whether class `kind` of the merged schema is the semantic layer's. */
bool isSemanticClass(uint16_t kind);

/**
 * The facets class `kind` of the merged schema belongs to: its methodology
 * module's name for a module's layer (SchemaLayer::module), "" for the core
 * facets (svcheck::facet), which every module builds; null for any other.
 */
const char *facetLayerOf(uint16_t kind);

/**
 * `root`, a node of layer `ns` as its root interface (e.g. a facet::IFacetNode
 * for "svcheck::facet"), as a Node of the merged schema's kinds; a null Node
 * when no such layer is installed or it has no classify.
 */
rf::Node layerNode(const char *ns, void *root);

}
}
