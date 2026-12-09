/*
 * Schema.cpp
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
 */
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "Schema.h"
#include "SemModel.h"
#include "Syntax.h"
#include "svcheck/facet/Layer.h"
#include "svcheck/facet/Registry.h"

namespace svcheck {
namespace host {

namespace {

SemanticLayer s_layer = SemanticLayer::None;

// The merged tables; they live as long as the process (install() keeps
// pointers to them).
struct Merged {
    std::vector<rf::ClassInfo>                  classes;
    std::vector<rf::FieldInfo>                  fields;
    std::vector<rf::EnumInfo>                   enums;
    std::vector<rf::StructInfo>                 structs;
    std::vector<std::vector<rf::StructFieldInfo>>   structFields;
};

// A layer of the merged schema and where its indexes start there.
struct Layer {
    std::string         ns;
    const rf::Schema    *schema;
    rf::Node            (*classify)(void *root);
    bool                local;      // its getters report its own kinds and indexes
    const char          *module = nullptr;  // the methodology module whose layer it is
    uint16_t            cls = 0;
    uint16_t            fld = 0;
    uint16_t            enm = 0;
    uint16_t            st = 0;

    bool contains(uint16_t kind) const {
        return kind > cls && kind <= cls + schema->numClasses;
    }
};

Merged s_merged;
// Per merged kind derived from another layer's class: the merged kind of its
// nearest base there (classes[kind].upcast casts the node to it); else 0.
std::vector<uint16_t> s_upKind;
// Per merged kind: the layers with classes deriving from it. Its layer's
// classify() stops at it; theirs find the node's own kind.
std::vector<std::vector<const Layer *>> s_derivedBy;
std::vector<SchemaLayer> s_added;
std::vector<Layer> s_layers;        // fixed at install; [0] the semantic layer when there is one
const rf::Schema *s_semantic = nullptr;

// A local layer's getters that need their results shifted (a base past 0,
// or a reference to another layer) are called through these wrappers, one
// per wrapped field: the engine's getters carry no context of their own.
constexpr size_t MaxWrapped = 512;

struct Wrap {
    const Layer         *layer;
    const Layer         *ref;       // the layer `ref` names; null when none
    rf::FieldInfo       field;
};

struct StructWrap {
    const Layer         *layer;
    const Layer         *ref;
    rf::StructFieldInfo field;
};

Wrap s_wraps[MaxWrapped];
size_t s_numWraps = 0;
StructWrap s_structWraps[MaxWrapped];
size_t s_numStructWraps = 0;

// `n` as the most derived kind a layer deriving from its kind knows.
void refine(rf::Node &n) {
    bool more = true;
    while (more && n.kind < s_derivedBy.size()) {
        more = false;
        for (const Layer *d : s_derivedBy[n.kind]) {
            rf::Node r = d->classify(n.ptr);
            if (r.kind) {
                n.kind = static_cast<uint16_t>(r.kind + d->cls);
                n.ptr = r.ptr;
                more = true;
                break;
            }
        }
    }
}

// A value read from `l`'s getters, in the merged schema's kinds and indexes.
rf::Value shift(const Layer &l, const Layer *ref, rf::Value v) {
    const Layer &t = ref ? *ref : l;
    switch (v.kind) {
    case rf::Value::Kind::Node:
        if (ref) {
            // gen-reflect leaves a reference set's nodes unclassified (kind 0)
            if (v.n.ptr) {
                v.n = ref->classify(v.n.ptr);
                if (v.n.kind && ref->local) {
                    v.n.kind += ref->cls;
                }
            }
        } else if (v.n.kind) {
            v.n.kind += l.cls;
        }
        refine(v.n);
        break;
    case rf::Value::Kind::Enum:
    case rf::Value::Kind::Flags:
        v.type += t.enm;
        break;
    case rf::Value::Kind::Struct:
        v.type += t.st;
        break;
    default:
        break;
    }
    return v;
}

uint16_t localKind(const Layer &l, uint16_t kind) {
    return static_cast<uint16_t>(kind - l.cls);
}

// A field inherited from another layer's class: the node as its base in the
// field's layer (`l`), so that layer's getters see one of their own kinds.
void upcastInto(const Layer &l, void *&obj, uint16_t &kind) {
    while (!l.contains(kind) && kind < s_upKind.size() && s_upKind[kind]) {
        obj = s_merged.classes[kind].upcast(obj);
        kind = s_upKind[kind];
    }
}

template <size_t I> rf::Value wrapGet(void *obj, uint16_t kind) {
    const Wrap &w = s_wraps[I];
    upcastInto(*w.layer, obj, kind);
    return shift(*w.layer, w.ref, w.field.get(obj, localKind(*w.layer, kind)));
}

template <size_t I> uint32_t wrapSize(void *obj, uint16_t kind) {
    const Wrap &w = s_wraps[I];
    upcastInto(*w.layer, obj, kind);
    return w.field.size(obj, localKind(*w.layer, kind));
}

template <size_t I> rf::Value wrapAt(void *obj, uint16_t kind, uint32_t idx) {
    const Wrap &w = s_wraps[I];
    upcastInto(*w.layer, obj, kind);
    return shift(*w.layer, w.ref, w.field.at(obj, localKind(*w.layer, kind), idx));
}

template <size_t I> rf::Value wrapStructGet(const void *st) {
    const StructWrap &w = s_structWraps[I];
    return shift(*w.layer, w.ref, w.field.get(st));
}

using GetFn = rf::Value (*)(void *, uint16_t);
using SizeFn = uint32_t (*)(void *, uint16_t);
using AtFn = rf::Value (*)(void *, uint16_t, uint32_t);
using StructGetFn = rf::Value (*)(const void *);

template <size_t... I> std::array<GetFn, MaxWrapped> getFns(std::index_sequence<I...>) {
    return {{&wrapGet<I>...}};
}
template <size_t... I> std::array<SizeFn, MaxWrapped> sizeFns(std::index_sequence<I...>) {
    return {{&wrapSize<I>...}};
}
template <size_t... I> std::array<AtFn, MaxWrapped> atFns(std::index_sequence<I...>) {
    return {{&wrapAt<I>...}};
}
template <size_t... I> std::array<StructGetFn, MaxWrapped> structGetFns(std::index_sequence<I...>) {
    return {{&wrapStructGet<I>...}};
}

[[noreturn]] void fail(const std::string &msg) {
    std::fprintf(stderr, "svcheck: %s\n", msg.c_str());
    std::abort();
}

const Layer *layerAt(uint16_t kind) {
    for (const Layer &l : s_layers) {
        if (l.contains(kind)) {
            return &l;
        }
    }
    return nullptr;
}

// A facet node's `at`: the semantic node it was keyed to; else none.
rf::Node facetAt(const rf::Node &n) {
    const Layer *l = layerAt(n.kind);
    if (!l || !(l->module || l->ns == "svcheck::facet")) {
        return rf::Node{};
    }
    for (uint16_t c = n.kind; c; c = s_merged.classes[c].super) {
        const rf::ClassInfo &ci = s_merged.classes[c];
        for (uint16_t i = ci.firstField; i < ci.firstField + ci.numFields; i++) {
            const rf::FieldInfo &f = s_merged.fields[i];
            if (f.type == rf::FieldType::Node && f.get && !std::strcmp(f.name, "at")) {
                rf::Value v = f.get(n.ptr, n.kind);
                return v.kind == rf::Value::Kind::Node ? v.n : rf::Node{};
            }
        }
    }
    return rf::Node{};
}

// A layer's location getter on `n`; a facet with none is where its `at` is.
bool layerLocation(const rf::Node &n, ast::Location &loc,
        bool (*rf::Schema::*get)(const rf::Node &, ast::Location &)) {
    const Layer *l = layerAt(n.kind);
    if (l && l->schema->*get) {
        rf::Node ln = n;
        if (l->local) {
            ln.kind = localKind(*l, n.kind);
        }
        if ((l->schema->*get)(ln, loc)) {
            return true;
        }
    }
    if (rf::Node at = facetAt(n)) {
        return layerLocation(at, loc, get);
    }
    loc = ast::Location();
    return false;
}

bool location(const rf::Node &n, ast::Location &loc) {
    return layerLocation(n, loc, &rf::Schema::location);
}

bool nameLocation(const rf::Node &n, ast::Location &loc) {
    return layerLocation(n, loc, &rf::Schema::nameLocation);
}

// The layer a field's `ref` ("NS::Name") names: NS is the layer's namespace
// or its trailing part ("sem" for svcheck::sem).
const Layer *refLayer(const Layer &from, const char *ref) {
    if (!ref) {
        return nullptr;
    }
    std::string r(ref);
    size_t sep = r.rfind("::");
    std::string ns = (sep == std::string::npos) ? std::string() : r.substr(0, sep);
    for (const Layer &l : s_layers) {
        bool match = (l.ns == ns) || (l.ns.size() > ns.size() + 2
            && l.ns.compare(l.ns.size() - ns.size() - 2, std::string::npos, "::" + ns) == 0);
        if (match && &l != &from) {
            if (!l.classify) {
                fail("layer '" + l.ns + "' cannot be referenced (no classify), "
                    "but layer '" + from.ns + "' names " + r);
            }
            return &l;
        }
    }
    fail("layer '" + from.ns + "' names " + r + ", whose layer is not installed");
}

uint16_t shiftedTarget(rf::FieldType type, uint16_t target, const Layer &l) {
    switch (type) {
    case rf::FieldType::Node: return target + l.cls;
    case rf::FieldType::Enum:
    case rf::FieldType::Flags: return target + l.enm;
    case rf::FieldType::Struct: return target + l.st;
    default: return target;
    }
}

bool needsWrap(const Layer &l, const char *ref) {
    return l.local && (ref || l.cls || l.enm || l.st);
}

// Appends `l`'s tables to the merged ones, its indexes shifted by its bases.
void append(const Layer &l) {
    static const std::array<GetFn, MaxWrapped> gets = getFns(std::make_index_sequence<MaxWrapped>());
    static const std::array<SizeFn, MaxWrapped> sizes = sizeFns(std::make_index_sequence<MaxWrapped>());
    static const std::array<AtFn, MaxWrapped> ats = atFns(std::make_index_sequence<MaxWrapped>());
    static const std::array<StructGetFn, MaxWrapped> structGets =
        structGetFns(std::make_index_sequence<MaxWrapped>());
    Merged &m = s_merged;
    const rf::Schema &s = *l.schema;
    s_upKind.resize(l.cls + s.numClasses + 1, 0);
    for (uint16_t i=1; i<=s.numClasses; i++) {
        rf::ClassInfo c = s.classes[i];
        if (c.superRef) {
            const Layer *ref = refLayer(l, c.superRef);
            if (!ref->local || !ref->cls) {
                // its getters take kinds unwrapped, so cannot be given ours
                fail("layer '" + l.ns + "' derives from " + c.superRef
                    + ", whose layer cannot be derived from");
            }
            if (ref->schema->classes[c.super].super) {
                // its classify() hands a root node to ours, not a c.super one
                fail("layer '" + l.ns + "' derives from " + c.superRef
                    + ", which is not the root of its layer");
            }
            c.super += ref->cls;
            s_derivedBy.resize(c.super + 1);
            auto &d = s_derivedBy[c.super];
            if (std::find(d.begin(), d.end(), &l) == d.end()) {
                if (!l.classify) {
                    fail("layer '" + l.ns + "' derives from " + c.superRef + " but has no classify");
                }
                d.push_back(&l);
            }
        } else if (c.super) {
            c.super += l.cls;
        }
        c.firstField += l.fld;
        m.classes.push_back(c);
    }
    // The nearest base in another layer, through this layer's own supers
    for (uint16_t i=1; i<=s.numClasses; i++) {
        uint16_t k = i;
        while (s.classes[k].super && !s.classes[k].superRef) {
            k = s.classes[k].super;
        }
        if (s.classes[k].superRef && s.classes[i].upcast) {
            s_upKind[l.cls + i] = m.classes[l.cls + k].super;
        }
    }
    for (uint16_t i=0; i<s.numFields; i++) {
        rf::FieldInfo f = s.fields[i];
        const Layer *ref = refLayer(l, f.ref);
        f.owner += l.cls;
        f.target = shiftedTarget((f.type == rf::FieldType::List) ? f.elem : f.type,
            f.target, ref ? *ref : l);
        if (needsWrap(l, f.ref)) {
            if (s_numWraps == MaxWrapped) {
                fail("more than " + std::to_string(MaxWrapped) + " fields in shifted layers");
            }
            size_t w = s_numWraps++;
            s_wraps[w] = Wrap{&l, ref, s.fields[i]};
            f.get = f.get ? gets[w] : nullptr;
            f.size = f.size ? sizes[w] : nullptr;
            f.at = f.at ? ats[w] : nullptr;
        }
        m.fields.push_back(f);
    }
    for (uint16_t i=0; i<s.numEnums; i++) {
        m.enums.push_back(s.enums[i]);
    }
    for (uint16_t i=0; i<s.numStructs; i++) {
        const rf::StructInfo &si = s.structs[i];
        std::vector<rf::StructFieldInfo> sf(si.fields, si.fields + si.numFields);
        for (rf::StructFieldInfo &f : sf) {
            const Layer *ref = refLayer(l, f.ref);
            if (f.type == rf::FieldType::Enum || f.type == rf::FieldType::Flags) {
                f.target += (ref ? *ref : l).enm;
            }
            if (needsWrap(l, f.ref) && f.get) {
                if (s_numStructWraps == MaxWrapped) {
                    fail("more than " + std::to_string(MaxWrapped)
                        + " struct fields in shifted layers");
                }
                size_t w = s_numStructWraps++;
                s_structWraps[w] = StructWrap{&l, ref, f};
                f.get = structGets[w];
            }
        }
        m.structFields.push_back(std::move(sf));
        m.structs.push_back(rf::StructInfo{si.name, si.numFields, nullptr});
    }
}

rf::Node classifySem(void *root) {
    return semNode(static_cast<sem::ISemNode *>(root));
}

}

bool semanticLayerOf(const std::string &name, SemanticLayer &layer) {
    if (name == "none") {
        layer = SemanticLayer::None;
    } else if (name == "model") {
        layer = SemanticLayer::Model;
    } else {
        return false;
    }
    return true;
}

void addSchemaLayer(const SchemaLayer &l) {
    if (rf::installed()) {
        fail(std::string("layer '") + l.ns + "' added after the schema was installed");
    }
    s_added.push_back(l);
}

void installSchema(SemanticLayer layer) {
    if (rf::installed()) {
        return;
    }
    s_layer = layer;
    switch (layer) {
    case SemanticLayer::Model: s_semantic = &semModelSchema(); break;
    case SemanticLayer::None: s_semantic = nullptr; break;
    }

    // Fixed before any is appended: wrappers and refs point into it.
    s_layers.reserve(s_added.size() + facet::methodologies().size() + 3);
    if (s_semantic) {
        s_layers.push_back(Layer{"svcheck::sem", s_semantic, &classifySem, true});
    }
    s_layers.push_back(Layer{"svcheck::syntax", &syntaxSchema(), nullptr, false});
    const Layer *syntax = &s_layers.back();
    // The core facets point into the model; always installed with it (the
    // order is fixed per process, and an unused layer costs nothing).
    if (s_semantic) {
        s_layers.push_back(Layer{"svcheck::facet", &facet::facetSchema(),
            &facet::classifyFacet, true});
    }
    if (s_semantic) {
        // Modules' own kinds, deriving from the core facets
        for (const facet::IMethodology *mm : facet::methodologies()) {
            if (const facet::ModuleLayer *ml = mm->layer()) {
                s_layers.push_back(Layer{ml->ns, ml->schema, ml->classify, true, mm->info().name});
            }
        }
    }
    for (const SchemaLayer &a : s_added) {
        s_layers.push_back(Layer{a.ns, a.schema, a.classify, true, a.module});
    }

    // Each layer's indexes start past the earlier layers' (a reference may
    // name a later layer, so all bases are set before any is appended).
    uint16_t cls = 0, fld = 0, enm = 0, st = 0;
    for (Layer &l : s_layers) {
        l.cls = cls;
        l.fld = fld;
        l.enm = enm;
        l.st = st;
        cls += l.schema->numClasses;
        fld += l.schema->numFields;
        enm += l.schema->numEnums;
        st += l.schema->numStructs;
    }
    setSyntaxBases(syntax->cls, syntax->fld, syntax->enm, syntax->st);

    Merged &m = s_merged;
    m.classes.push_back(rf::ClassInfo{"", 0, 0, 0});
    for (const Layer &l : s_layers) {
        append(l);
    }
    for (size_t i=0; i<m.structs.size(); i++) {
        m.structs[i].fields = m.structFields[i].data();
    }

    std::set<std::string> names;
    for (size_t i=1; i<m.classes.size(); i++) {
        if (!names.insert(m.classes[i].name).second) {
            fail(std::string("class name '") + m.classes[i].name
                + "' is in more than one schema layer");
        }
    }

    rf::Schema s;
    s.numClasses = static_cast<uint16_t>(m.classes.size() - 1);
    s.classes = m.classes.data();
    s.fields = m.fields.data();
    s.numFields = static_cast<uint16_t>(m.fields.size());
    s.enums = m.enums.data();
    s.numEnums = static_cast<uint16_t>(m.enums.size());
    s.structs = m.structs.data();
    s.numStructs = static_cast<uint16_t>(m.structs.size());
    s.location = &location;
    s.nameLocation = &nameLocation;
    rf::install(s);
}

SemanticLayer installedLayer() {
    return s_layer;
}

bool isSemanticClass(uint16_t kind) {
    return s_semantic && kind >= 1 && kind <= s_semantic->numClasses;
}

const char *facetLayerOf(uint16_t kind) {
    for (const Layer &l : s_layers) {
        if (l.contains(kind)) {
            return l.module ? l.module : l.ns == "svcheck::facet" ? "" : nullptr;
        }
    }
    return nullptr;
}

rf::Node layerNode(const char *ns, void *root) {
    for (const Layer &l : s_layers) {
        if (l.ns == ns && l.classify && root) {
            rf::Node n = l.classify(root);
            if (n.kind && l.local) {
                n.kind += l.cls;
            }
            return n;
        }
    }
    return rf::Node{};
}

}
}
