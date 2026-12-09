/*
 * Layer.cpp -- the svcheck::facet schema layer from the generated tables.
 */
#include "svcheck/facet/Layer.h"
#include "reflect/Reflect.h"

namespace svcheck {
namespace facet {

const ast::reflect::Schema &facetSchema() {
    static const ast::reflect::Schema s = [] {
        ast::reflect::Schema r;
        r.numClasses = reflect::NumClasses;
        r.classes = reflect::classes;
        r.fields = reflect::fields;
        r.numFields = reflect::numFields;
        r.enums = reflect::enums;
        r.numEnums = reflect::numEnums;
        r.structs = reflect::structs;
        r.numStructs = reflect::numStructs;
        return r;
    }();
    return s;
}

ast::reflect::Node classifyFacet(void *root) {
    return reflect::classify(static_cast<IFacetNode *>(root));
}

} // namespace facet
} // namespace svcheck
