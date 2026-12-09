/*
 * Toy.cpp -- a toy methodology module for the tests (svcheck-plan P2.7a).
 *
 * It exercises the module hooks a real one (UVM, FW-HDL) uses: detect,
 * extract into core facets, a kind of its own deriving from
 * facet::FacetNode (ToyTag, tests/meth/toy/ast/toy.yaml), and a CEL function
 * tagged with the module.
 *
 * The toy methodology: a design that has a package `toy_pkg` uses it; each
 * class deriving from `toy_pkg::toy_comp` is a component type, and each
 * `toy_connect("a", "b")` call in its `build` method is a connection; each
 * component type has a ToyTag labelled `tag:<class name>`.
 *
 * Compiled into libsvcheck, registered only when the environment variable
 * SVCHECK_TEST_MODULES names `toy` (comma-separated), so a normal run never
 * sees it.
 */
#include <cstdlib>
#include <string>
#include "cel/CelFunctions.h"
#include "svcheck/facet/IMethodology.h"
#include "svcheck/facet/Registry.h"
#include "svcheck/sem/ICall.h"
#include "svcheck/sem/IPackage.h"
#include "svcheck/sem/IExprStmt.h"
#include "ToyTag.h"
#include "gen/reflect/Reflect.h"

namespace svcheck {
namespace toy {

namespace cel = svcheck::lint::cel;

static cel::Value toyTagImpl(cel::CallArgs &c) {
    return cel::Value::string("toy:" + c[0].s);
}

static void toyLib(cel::FunctionRegistry &r) {
    r.add("toy_tag_string", "toy_tag(string) -> string", &toyTagImpl, cel::Cost::Constant,
        "The toy methodology's tag for a name, `toy:<name>` (tests only).");
}

static const ast::reflect::Schema &toySchema() {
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

static ast::reflect::Node classifyToy(void *root) {
    return reflect::classify(static_cast<facet::IFacetNode *>(root));
}

class ToyMethodology : public facet::IMethodology {
public:
    const facet::ModuleInfo &info() const override {
        static const facet::ModuleInfo mi{"toy", "a toy methodology for the tests",
                                          facet::kApiVersion, 1, {}};
        return mi;
    }

    const facet::ModuleLayer *layer() const override {
        static const facet::ModuleLayer ml{"svcheck::toy", &toySchema(), &classifyToy};
        return &ml;
    }

    void (*functions() const)(cel::FunctionRegistry &r) override { return &toyLib; }

    facet::Detection detect(const sem::IDesign &d) const override {
        facet::Detection det;
        for (const sem::IPackageUP &p : d.getPackages()) {
            if (p->getName() == "toy_pkg") {
                det.present = true;
                det.scope.push_back(p.get());
                det.evidence = "package toy_pkg";
            }
        }
        return det;
    }

    void extract(facet::IExtractContext &cx) const override {
        const sem::IClass *base = cx.index().classByName("toy_pkg::toy_comp");
        if (!base) {
            return;
        }
        for (const sem::IClass *cls : cx.index().subclasses(base)) {
            if (!cx.step()) {
                return;
            }
            facet::IComponentType *ct = cx.build().componentType(cls);
            ToyTag *tag = new ToyTag("tag:" + cls->getName());
            tag->setKey("tag:" + cls->getName());
            cx.build().add(tag, cls);
            const sem::ISubroutine *build = cx.recognise().bodyOf(cls, "build");
            if (!build) {
                continue;
            }
            for (const facet::StmtSite &s : cx.recognise().statementsIn(build)) {
                const auto *es = dynamic_cast<const sem::IExprStmt *>(s.stmt);
                const auto *call = es ? dynamic_cast<const sem::ICall *>(es->getExpr()) : nullptr;
                if (!call || call->getName() != "toy_connect" || call->getArgs().size() != 2) {
                    continue;
                }
                auto from = cx.recognise().constString(call->getArgs()[0].get());
                auto to = cx.recognise().constString(call->getArgs()[1].get());
                if (from && to) {
                    cx.build().connection(ct, *from, *to, facet::ConnectionKind::Connect, call);
                }
            }
        }
    }
};

static bool wanted() {
    const char *v = std::getenv("SVCHECK_TEST_MODULES");
    if (!v) {
        return false;
    }
    std::string s = std::string(",") + v + ",";
    return s.find(",toy,") != std::string::npos;
}

static const bool s_registered = wanted() && facet::registerMethodology(new ToyMethodology());

} // namespace toy
} // namespace svcheck
