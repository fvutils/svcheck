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
 * member; for each test class, a Root whose instance tree follows the
 * `T::type_id::create("name", this)` calls of each build_phase; a ConfigSet
 * or ConfigGet for each `uvm_config_db#(T)::set`/`get` call in user code.
 * Overrides and sequences follow in P2.7b.
 *
 * Always registered: compiled into libsvcheck, it adds itself to the
 * methodology registry at load time.
 */
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "svcheck/facet/IMethodology.h"
#include "svcheck/facet/Registry.h"
#include "svcheck/sem/IAssign.h"
#include "svcheck/sem/ICall.h"
#include "svcheck/sem/IConversion.h"
#include "svcheck/sem/IExprStmt.h"
#include "svcheck/sem/ILiteral.h"
#include "svcheck/sem/INamedValue.h"
#include "svcheck/sem/IOpaqueExpr.h"
#include "svcheck/sem/IPackage.h"
#include "svcheck/sem/ITypeRef.h"
#include "svcheck/sem/IVariable.h"
#include "ConfigGet.h"
#include "ConfigSet.h"
#include "sem/impl/VisitorBase.h"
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

/** `e` without the implicit or written conversions around it. */
static const sem::IExpr *unwrap(const sem::IExpr *e) {
    while (auto *c = dynamic_cast<const sem::IConversion *>(e)) {
        e = c->getOperand();
    }
    return e;
}

/** The deepest instance tree built below a test; deeper is Havoc{Unmodelled}. */
static const int kMaxDepth = 32;

using TypeMap = std::map<const sem::IClass *, facet::IComponentType *>;

/** Builds one test's instance tree from the create calls of build_phase. */
class TreeBuilder {
public:
    TreeBuilder(facet::IExtractContext &cx, const TypeMap &types, facet::IRoot *root)
        : m_cx(cx), m_types(types), m_root(root) {}

    /** Adds the instances `cls`'s build_phase creates below `parent`. */
    bool expand(facet::IInstance *parent, const sem::IClass *cls, int depth) {
        if (depth >= kMaxDepth) {
            m_cx.build().havoc(m_root, facet::HavocKind::Unmodelled, cls);
            return true;
        }
        return body(parent, m_cx.recognise().bodyOf(cls, "build_phase"), depth, 0);
    }

private:
    /** The create calls of `sub`, and of the base build_phases it calls with `super.`. */
    bool body(facet::IInstance *parent, const sem::ISubroutine *sub, int depth, int supers) {
        const facet::IRecognisers &rx = m_cx.recognise();
        for (const facet::StmtSite &site : rx.statementsIn(sub)) {
            auto *es = dynamic_cast<const sem::IExprStmt *>(site.stmt);
            const sem::IExpr *e = es ? unwrap(es->getExpr()) : nullptr;
            if (auto *a = dynamic_cast<const sem::IAssign *>(e)) {
                e = unwrap(a->getRhs());
            }
            auto *call = const_cast<sem::ICall *>(dynamic_cast<const sem::ICall *>(e));
            if (!call) {
                continue;
            }
            if (!m_cx.step()) {
                m_cx.build().havoc(m_root, facet::HavocKind::Budget, call);
                return false;
            }
            if (call->getIsSuper() && call->getName() == "build_phase" && supers < kMaxDepth) {
                if (!body(parent, call->getSubroutine(), depth, supers+1)) {
                    return false;
                }
                continue;
            }
            const sem::ITypeRef *reg = call->getClassType();
            const sem::IClass *regCls = reg ? const_cast<sem::ITypeRef *>(reg)->getClassDecl() : nullptr;
            if (call->getName() != "create" || !regCls
                    || std::string_view(regCls->getQname()) != "uvm_pkg::uvm_component_registry") {
                continue;
            }
            const sem::ITypeRef *t = rx.typeArg(reg, "T");
            sem::IClass *req = t ? const_cast<sem::ITypeRef *>(t)->getClassDecl() : nullptr;
            if (!req) {
                continue;
            }
            // A name computed at run time is empty; its path segment is `*`.
            std::optional<std::string> name;
            if (!call->getArgs().empty()) {
                name = rx.constString(call->getArgs()[0].get());
            }
            auto it = m_types.find(req);
            facet::IInstance *inst = m_cx.build().instance(
                m_root, parent, name ? *name : "*",
                it != m_types.end() ? it->second : nullptr,
                facet::CreatedBy::Factory, call);
            if (!name) {
                inst->setName("");
            }
            inst->setRequested(req);
            if (site.inLoop || !name) {
                inst->setMultiplicity(-1);
            }
            if (!expand(inst, req, depth+1)) {
                return false;
            }
        }
        return true;
    }

    facet::IExtractContext  &m_cx;
    const TypeMap           &m_types;
    facet::IRoot            *m_root;
};

/** `cntxt` as ConfigSet/ConfigGet record it: `this`, `null`, or empty. */
static std::string cntxtOf(const sem::IExpr *e) {
    e = unwrap(e);
    if (auto *nv = dynamic_cast<const sem::INamedValue *>(e)) {
        return nv->getName() == "this" ? "this" : "";
    }
    if (auto *l = dynamic_cast<const sem::ILiteral *>(e)) {
        return l->getText() == "null" ? "null" : "";
    }
    if (auto *o = dynamic_cast<const sem::IOpaqueExpr *>(e)) {
        return o->getSlangKind() == "NullLiteral" ? "null" : "";
    }
    return "";
}

/**
 * Collects the `uvm_config_db#(T)::set`/`get` calls of user code with the
 * class whose method makes each (null in a module).
 */
class ConfigCalls : public sem::VisitorBase {
public:
    struct Site { sem::ICall *call; sem::IClass *owner; };
    std::vector<Site> sites;

    void visitPackage(sem::IPackage *i) override {
        scoped(i->getInLibrary(), m_cls, [&] { VisitorBase::visitPackage(i); });
    }

    void visitSubroutine(sem::ISubroutine *i) override {
        scoped(i->getInLibrary(), m_cls, [&] { VisitorBase::visitSubroutine(i); });
    }

    void visitClass(sem::IClass *i) override {
        if (!m_seen.emplace(i, true).second) {
            return;     // reached again (through a type reference)
        }
        scoped(i->getInLibrary(), i, [&] { VisitorBase::visitClass(i); });
    }

    void visitCall(sem::ICall *i) override {
        const sem::ITypeRef *t = i->getClassType();
        const sem::IClass *cls = t ? const_cast<sem::ITypeRef *>(t)->getClassDecl() : nullptr;
        if (!m_lib && cls && (i->getName() == "set" || i->getName() == "get")
                && std::string_view(cls->getQname()) == "uvm_pkg::uvm_config_db") {
            sites.push_back({i, m_cls});
        }
        VisitorBase::visitCall(i);
    }

private:
    template <class F> void scoped(bool lib, sem::IClass *cls, F f) {
        bool outerLib = m_lib;
        sem::IClass *outerCls = m_cls;
        m_lib = lib;
        m_cls = cls;
        f();
        m_lib = outerLib;
        m_cls = outerCls;
    }

    std::map<const sem::IClass *, bool> m_seen;
    bool                                m_lib = false;
    sem::IClass                         *m_cls = nullptr;
};

/** A ConfigSet or ConfigGet for each config_db call of user code. */
static void extractConfig(facet::IExtractContext &cx) {
    ConfigCalls cc;
    const_cast<sem::IDesign &>(cx.design()).accept(&cc);
    const facet::IRecognisers &rx = cx.recognise();
    for (const ConfigCalls::Site &s : cc.sites) {
        if (!cx.step()) {
            return;
        }
        const auto &args = s.call->getArgs();
        std::string cntxt, inst = "*", field;
        if (args.size() >= 3) {
            cntxt = cntxtOf(args[0].get());
            inst = rx.constString(args[1].get()).value_or("*");
            field = rx.constString(args[2].get()).value_or("");
        }
        sem::ITypeRef *t = const_cast<sem::ITypeRef *>(rx.typeArg(s.call->getClassType(), "T"));
        if (s.call->getName() == "set") {
            ConfigSet *n = new ConfigSet();
            n->setField(field); n->setInstName(inst); n->setCntxt(cntxt);
            n->setValueType(t); n->setOwner(s.owner);
            cx.build().add(n, s.call);
        } else {
            ConfigGet *n = new ConfigGet();
            n->setField(field); n->setInstName(inst); n->setCntxt(cntxt);
            n->setValueType(t); n->setOwner(s.owner);
            cx.build().add(n, s.call);
        }
    }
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
        TypeMap types;
        std::vector<const sem::IClass *> tests;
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
            types[cls] = ct;
            for (const auto &r : kRoles) {
                if (ix.derivesFrom(cls, r.qname)) {
                    ct->getRoles().push_back(r.role);
                    if (std::string_view(r.role) == "test") {
                        tests.push_back(cls);
                    }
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
        // run_test's argument is a run-time string: every test class is a root,
        // its instance `uvm_test_top`.
        for (const sem::IClass *cls : tests) {
            facet::IRoot *root = cx.build().root(cls->getName(), cls);
            root->setRunConfig("+UVM_TESTNAME=" + std::string(cls->getName()));
            facet::IInstance *top = cx.build().instance(
                root, nullptr, "uvm_test_top", types[cls], facet::CreatedBy::Factory, nullptr);
            top->setRequested(const_cast<sem::IClass *>(cls));
            if (!TreeBuilder(cx, types, root).expand(top, cls, 0)) {
                return;
            }
        }
        extractConfig(cx);
    }
};

static const bool s_registered = facet::registerMethodology(new UvmMethodology());

} // namespace uvm
} // namespace svcheck
