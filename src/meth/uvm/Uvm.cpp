/*
 * Uvm.cpp -- the UVM methodology module (svcheck-plan P2.7b).
 *
 * The module applies to a design that has the package `uvm_pkg`. Its own
 * facet kinds (ConfigSet, ConfigGet, FactoryOverride, SequenceStart) are a
 * schema layer deriving from the core facets (src/meth/uvm/ast/uvm.yaml).
 * Extraction is filled in by later parts of P2.7b.
 *
 * Always registered: compiled into libsvcheck, it adds itself to the
 * methodology registry at load time.
 */
#include "svcheck/facet/IMethodology.h"
#include "svcheck/facet/Registry.h"
#include "svcheck/sem/IPackage.h"
#include "ConfigSet.h"
#include "gen/reflect/Reflect.h"

namespace svcheck {
namespace uvm {

static const ast::reflect::Schema &uvmSchema() {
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

static ast::reflect::Node classifyUvm(void *root) {
    return reflect::classify(static_cast<facet::IFacetNode *>(root));
}

class UvmMethodology : public facet::IMethodology {
public:
    const facet::ModuleInfo &info() const override {
        static const facet::ModuleInfo mi{"uvm", "UVM testbenches (uvm_pkg)",
                                          facet::kApiVersion, 1, {}};
        return mi;
    }

    const facet::ModuleLayer *layer() const override {
        static const facet::ModuleLayer ml{"svcheck::uvm", &uvmSchema(), &classifyUvm};
        return &ml;
    }

    facet::Detection detect(const sem::IDesign &d) const override {
        facet::Detection det;
        for (const sem::IPackageUP &p : d.getPackages()) {
            if (p->getName() == "uvm_pkg") {
                det.present = true;
                det.scope.push_back(p.get());
                det.evidence = "package uvm_pkg";
            }
        }
        return det;
    }

    void extract(facet::IExtractContext &) const override {}
};

static const bool s_registered = facet::registerMethodology(new UvmMethodology());

} // namespace uvm
} // namespace svcheck
