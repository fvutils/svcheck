/*
 * Uvm.cpp -- the UVM methodology module (svcheck-plan P2.7b).
 *
 * The module applies to a design that has the package `uvm_pkg`. Its own
 * facet kinds (ConfigSet, ConfigGet, FactoryOverride, SequenceStart) are a
 * schema layer deriving from the core facets (src/meth/uvm/ast/uvm.yaml).
 *
 * Extracted so far: a ComponentType for each user class deriving from
 * uvm_component, with roles from the uvm_pkg classes it derives from
 * (`driver`, `agent`, ...) and an EndpointDecl for each port, export or imp
 * member. Instances, config_db, overrides and sequences follow in P2.7b.
 *
 * Always registered: compiled into libsvcheck, it adds itself to the
 * methodology registry at load time.
 */
#include <string>
#include <string_view>
#include <vector>
#include "svcheck/facet/IMethodology.h"
#include "svcheck/facet/Registry.h"
#include "svcheck/sem/IPackage.h"
#include "svcheck/sem/ITypeRef.h"
#include "svcheck/sem/IVariable.h"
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

/** The roles a class deriving from uvm_pkg's `qname` has. */
static const struct { const char *qname; const char *role; } kRoles[] = {
    {"uvm_pkg::uvm_test", "test"},
    {"uvm_pkg::uvm_env", "env"},
    {"uvm_pkg::uvm_agent", "agent"},
    {"uvm_pkg::uvm_driver", "driver"},
    {"uvm_pkg::uvm_monitor", "monitor"},
    {"uvm_pkg::uvm_sequencer_base", "sequencer"},
    {"uvm_pkg::uvm_scoreboard", "scoreboard"},
    {"uvm_pkg::uvm_subscriber", "subscriber"},
};

static bool inUvmPkg(const sem::IClass *cls) {
    return std::string_view(cls->getQname()).substr(0, 9) == "uvm_pkg::";
}

static bool endsWith(std::string_view s, std::string_view t) {
    return s.size() >= t.size() && s.substr(s.size() - t.size()) == t;
}

/**
 * Whether the class of a member's type is a UVM endpoint: the nearest
 * uvm_pkg class it derives from is named `uvm_<link>_port`, `_export` or
 * `_imp`. Sets `role` and `link` (`analysis`, `blocking_put`).
 */
static bool endpointOf(sem::IClass *cls,
                       facet::EndpointRole &role, std::string &link) {
    for (int n=0; cls && n<1024; n++, cls = cls->getBase()) {
        if (!inUvmPkg(cls)) {
            continue;
        }
        std::string_view name = cls->getName();
        if (name.substr(0, 4) != "uvm_") {
            return false;
        }
        static const struct { const char *suffix; facet::EndpointRole role; } kinds[] = {
            {"_port", facet::EndpointRole::Port},
            {"_export", facet::EndpointRole::Export},
            {"_imp", facet::EndpointRole::Imp},
        };
        for (const auto &k : kinds) {
            std::string_view sfx = k.suffix;
            if (endsWith(name, sfx) && name.size() > 4 + sfx.size()) {
                role = k.role;
                link = std::string(name.substr(4, name.size() - 4 - sfx.size()));
                return true;
            }
        }
        return false;
    }
    return false;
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

    void extract(facet::IExtractContext &cx) const override {
        const facet::IModelIndex &ix = cx.index();
        const sem::IClass *base = ix.classByName("uvm_pkg::uvm_component");
        if (!base) {
            return;
        }
        // Every class below uvm_component; uvm_pkg's own are not user types.
        std::vector<const sem::IClass *> work(ix.subclasses(base));
        for (size_t i=0; i<work.size(); i++) {
            const sem::IClass *cls = work[i];
            const auto &sub = ix.subclasses(cls);
            work.insert(work.end(), sub.begin(), sub.end());
            if (inUvmPkg(cls)) {
                continue;
            }
            if (!cx.step()) {
                return;
            }
            facet::IComponentType *ct = cx.build().componentType(cls);
            for (const auto &r : kRoles) {
                if (ix.derivesFrom(cls, r.qname)) {
                    ct->getRoles().push_back(r.role);
                }
            }
            for (const sem::IDeclUP &m : cls->getMembers()) {
                auto *v = dynamic_cast<sem::IVariable *>(m.get());
                sem::ITypeRef *t = v ? v->getType() : nullptr;
                facet::EndpointRole role;
                std::string link;
                if (!t || !t->getIsClass() || !endpointOf(t->getClassDecl(), role, link)) {
                    continue;
                }
                facet::IEndpointDecl *ep = cx.build().endpoint(ct, m.get(), role, link);
                if (!t->getArgs().empty()) {
                    ep->setIfType(t->getArgs()[0]);
                }
            }
        }
    }
};

static const bool s_registered = facet::registerMethodology(new UvmMethodology());

} // namespace uvm
} // namespace svcheck
