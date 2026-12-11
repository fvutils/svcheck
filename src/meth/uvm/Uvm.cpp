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
 * or ConfigGet for each `uvm_config_db#(T)::set`/`get` call in user code, a
 * ConfigGet (byFieldMacro) for each field a user component registers with a
 * `uvm_field_*` macro (apply_config_settings reads it), a
 * FactoryOverride for each factory override, a SequenceStart for each
 * `seq.start(sqr)`.
 *
 * CEL functions: `config_sets(get)` and `config_gets(set)`, the config_db
 * calls that pair with one by field name (svcheck-plan P2.8, level 1).
 *
 * Always registered: compiled into libsvcheck, it adds itself to the
 * methodology registry at load time.
 */
#include <algorithm>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include "cel/CelFunctions.h"
#include "cel/CelNode.h"
#include "cel/CelValue.h"
#include "run/Context.h"
#include "run/Walker.h"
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
#include "svcheck/sem/IStmt.h"
#include "svcheck/sem/ITypeRef.h"
#include "svcheck/sem/IVariable.h"
#include "ConfigGet.h"
#include "Creates.h"
#include "ConfigSet.h"
#include "FactoryOverride.h"
#include "SequenceStart.h"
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

/** Whether `sub` is a member of `cls` itself (not inherited). */
static bool declares(const sem::IClass *cls, const sem::ISubroutine *sub) {
    for (const sem::IDeclUP &m : cls->getMembers()) {
        if (m.get() == sub) {
            return true;
        }
    }
    return false;
}

/** One create or component `new` call that a build_phase makes. */
struct CreateSite {
    sem::IClass         *req;       // the class asked for
    const sem::IExpr    *nameArg;   // the name argument, or null
    facet::CreatedBy    by;
    sem::IExpr          *site;
    bool                inLoop;
};

/**
 * Calls `fn` for each create and component `new` call of `sub`, of the base
 * build_phases it calls with `super.` (when `viaSuper`), and of the helper
 * methods it calls on `this`. False when `fn` is, or when the budget runs out
 * (`outOfBudget` is told where).
 */
static bool forEachCreate(facet::IExtractContext &cx, const sem::ISubroutine *sub,
        bool viaSuper, int calls, const std::function<bool(const CreateSite &)> &fn,
        const std::function<void(sem::IExpr *)> &outOfBudget) {
    const facet::IRecognisers &rx = cx.recognise();
    for (const facet::StmtSite &site : rx.statementsIn(sub)) {
        auto *es = dynamic_cast<const sem::IExprStmt *>(site.stmt);
        const sem::IExpr *e = es ? unwrap(es->getExpr()) : nullptr;
        if (auto *a = dynamic_cast<const sem::IAssign *>(e)) {
            e = unwrap(a->getRhs());
        }
        if (auto *nc = dynamic_cast<const sem::INewClass *>(e); nc && !nc->getIsSuper()) {
            // `x = new("x", this)` of a component (not a port or export).
            auto *ncm = const_cast<sem::INewClass *>(nc);
            sem::ITypeRef *t = ncm->getType();
            sem::IClass *req = t ? t->getClassDecl() : nullptr;
            if (!req || !cx.index().derivesFrom(req, "uvm_pkg::uvm_component")) {
                continue;
            }
            if (!cx.step()) {
                outOfBudget(ncm);
                return false;
            }
            const sem::IExpr *arg = nc->getArgs().empty() ? nullptr : nc->getArgs()[0].get();
            if (!fn({req, arg, facet::CreatedBy::New, ncm, site.inLoop})) {
                return false;
            }
            continue;
        }
        auto *call = const_cast<sem::ICall *>(dynamic_cast<const sem::ICall *>(e));
        if (!call) {
            continue;
        }
        if (!cx.step()) {
            outOfBudget(call);
            return false;
        }
        // `super.build_phase(phase)`, or a helper of this class (`build_agents()`).
        const sem::ISubroutine *callee = call->getSubroutine();
        bool helper = callee && !call->getIsSuper() && !call->getReceiver()
            && !call->getIsSystem()
            && !callee->getInLibrary();
        bool super = call->getIsSuper() && call->getName() == "build_phase";
        if (super || helper) {
            if ((helper || viaSuper) && calls < kMaxDepth
                    && !forEachCreate(cx, callee, viaSuper, calls+1, fn, outOfBudget)) {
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
        const sem::IExpr *arg = call->getArgs().empty() ? nullptr : call->getArgs()[0].get();
        if (!fn({req, arg, facet::CreatedBy::Factory, call, site.inLoop})) {
            return false;
        }
    }
    return true;
}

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
        return forEachCreate(m_cx, m_cx.recognise().bodyOf(cls, "build_phase"), true, 0,
            [&](const CreateSite &c) {
                return add(parent, c.req, c.nameArg, c.by, c.site, c.inLoop, depth);
            },
            [&](sem::IExpr *at) { m_cx.build().havoc(m_root, facet::HavocKind::Budget, at); });
    }

private:
    /** Adds an instance of `req` named by `nameArg` below `parent`, and what it builds. */
    bool add(facet::IInstance *parent, sem::IClass *req, const sem::IExpr *nameArg,
             facet::CreatedBy by, sem::IExpr *site, bool inLoop, int depth) {
        // A name computed at run time is empty; its path segment is `*`.
        std::optional<std::string> name;
        if (nameArg) {
            name = m_cx.recognise().constString(nameArg);
        }
        auto it = m_types.find(req);
        facet::IInstance *inst = m_cx.build().instance(
            m_root, parent, name ? *name : "*",
            it != m_types.end() ? it->second : nullptr, by, site);
        if (!name) {
            inst->setName("");
        }
        inst->setRequested(req);
        if (inLoop || !name) {
            inst->setMultiplicity(-1);
        }
        return expand(inst, req, depth+1);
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

static std::string_view qnameOf(sem::ICall *call) {
    sem::ITypeRef *t = call->getClassType();
    const sem::IClass *cls = t ? t->getClassDecl() : nullptr;
    return cls ? std::string_view(cls->getQname()) : std::string_view();
}

/**
 * Collects the calls of user code that become facets (config_db set/get,
 * factory overrides, sequence starts) with the class or module and method
 * making each, and the user classes by name.
 */
class UvmCalls : public sem::VisitorBase {
public:
    enum class Kind { Config, Override, Start };
    struct Site {
        Kind kind; sem::ICall *call; sem::IDecl *owner; std::string method;
        /** Under an if, case or loop of its method whose condition is not the call's. */
        bool guarded = false;
        /** The if whose condition holds the call, if any. */
        sem::IIf *condIf = nullptr;
    };
    std::vector<Site> sites;
    std::map<std::string, std::vector<sem::IClass *>> classes;
    /** The names of every class, user and library. */
    std::set<std::string> names;
    /** A class property named in a `uvm_field_*` expansion of its class: once each. */
    struct Field { sem::IClass *cls; sem::IVariable *var; sem::INamedValue *at; };
    std::vector<Field> fields;

    void visitPackage(sem::IPackage *i) override {
        scoped(i->getInLibrary(), m_cls, m_method, [&] { VisitorBase::visitPackage(i); });
    }

    void visitDefinition(sem::IDefinition *i) override {
        scoped(i->getInLibrary(), i, m_method, [&] { VisitorBase::visitDefinition(i); });
    }

    void visitSubroutine(sem::ISubroutine *i) override {
        scoped(i->getInLibrary(), m_cls, i->getName(), [&] { VisitorBase::visitSubroutine(i); });
    }

    void visitClass(sem::IClass *i) override {
        if (!m_seen.emplace(i, true).second) {
            return;     // reached again (through a type reference)
        }
        names.insert(i->getName());
        if (!i->getInLibrary()) {
            classes[i->getName()].push_back(i);
        }
        scoped(i->getInLibrary(), i, m_method, [&] { VisitorBase::visitClass(i); });
    }

    void visitCall(sem::ICall *i) override {
        std::string_view q = qnameOf(i);
        const std::string &n = i->getName();
        if (m_lib || q.empty()) {
        } else if ((n == "set" || n == "get") && q == "uvm_pkg::uvm_config_db") {
            sites.push_back({Kind::Config, i, m_cls, m_method, m_guard > 0, m_condIf});
        } else if (n.rfind("set_", 0) == 0 && n.find("_override") != std::string::npos
                && (q == "uvm_pkg::uvm_component" || q == "uvm_pkg::uvm_factory"
                    || q == "uvm_pkg::uvm_default_factory"
                    || q == "uvm_pkg::uvm_component_registry"
                    || q == "uvm_pkg::uvm_object_registry")) {
            sites.push_back({Kind::Override, i, m_cls, m_method});
        } else if (n == "start" && q == "uvm_pkg::uvm_sequence_base" && i->getReceiver()) {
            sites.push_back({Kind::Start, i, m_cls, m_method});
        }
        VisitorBase::visitCall(i);
    }

    void visitIf(sem::IIf *i) override {
        visitStmt(i);
        sem::IIf *outer = m_condIf;
        m_condIf = i;
        if (i->getCond()) {
            i->getCond()->accept(this);
        }
        m_condIf = outer;
        guard([&] {
            if (i->getIfTrue()) {
                i->getIfTrue()->accept(this);
            }
            if (i->getIfFalse()) {
                i->getIfFalse()->accept(this);
            }
        });
    }

    void visitCase(sem::ICase *i) override { guard([&] { VisitorBase::visitCase(i); }); }
    void visitLoop(sem::ILoop *i) override { guard([&] { VisitorBase::visitLoop(i); }); }

    // The macro of the nearest node above that has one, within the statement:
    // a macro argument (the field a `uvm_field_*` names) has none of its own.
    void visitSemNode(sem::ISemNode *i) override {
        if (!i->getMacro().empty() || dynamic_cast<sem::IStmt *>(i)) {
            m_macro = i->getMacro();
        }
        VisitorBase::visitSemNode(i);
    }

    void visitNamedValue(sem::INamedValue *i) override {
        auto *cls = dynamic_cast<sem::IClass *>(m_cls);
        auto *var = dynamic_cast<sem::IVariable *>(i->getDecl());
        if (!m_lib && cls && var && m_macro.rfind("uvm_field_", 0) == 0
                && m_fieldSeen.insert(var).second) {
            for (const sem::IDeclUP &m : cls->getMembers()) {
                if (m.get() == var) {
                    fields.push_back({cls, var, i});
                    break;
                }
            }
        }
        VisitorBase::visitNamedValue(i);
    }

private:
    template <class F> void guard(F f) {
        sem::IIf *outer = m_condIf;
        m_condIf = nullptr;
        m_guard++;
        f();
        m_guard--;
        m_condIf = outer;
    }

    template <class F> void scoped(bool lib, sem::IDecl *cls, const std::string &method, F f) {
        int outerGuard = m_guard;
        m_guard = 0;
        bool outerLib = m_lib;
        sem::IDecl *outerCls = m_cls;
        std::string outerMethod = m_method;
        m_lib = lib;
        m_cls = cls;
        m_method = method;
        f();
        m_lib = outerLib;
        m_cls = outerCls;
        m_method = outerMethod;
        m_guard = outerGuard;
    }

    std::map<const sem::IClass *, bool> m_seen;
    std::set<const sem::IVariable *>    m_fieldSeen;
    std::string                         m_macro;
    bool                                m_lib = false;
    sem::IDecl                          *m_cls = nullptr;   // class or definition
    std::string                         m_method;
    int                                 m_guard = 0;
    sem::IIf                            *m_condIf = nullptr;
};

/** Whether a statement reports a fatal or an error (`uvm_fatal, `uvm_error). */
class Reports : public sem::VisitorBase {
public:
    bool found = false;
    void visitCall(sem::ICall *i) override {
        const std::string &n = i->getName();
        if (n == "uvm_report_fatal" || n == "uvm_report_error") {
            found = true;
        }
        VisitorBase::visitCall(i);
    }
};

static bool reports(sem::IStmt *s) {
    Reports r;
    if (s) {
        s->accept(&r);
    }
    return r.found;
}

/** A ConfigSet or ConfigGet for a config_db call. */
static void configFacet(facet::IExtractContext &cx, const UvmCalls::Site &s) {
    const facet::IRecognisers &rx = cx.recognise();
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
        n->setGuarded(s.guarded);
        n->setFallback(s.condIf && !reports(s.condIf->getIfTrue())
            && !reports(s.condIf->getIfFalse()));
        cx.build().add(n, s.call);
    }
}

/** The class a factory type handle names: `T::get_type()` or `T::type_id::get()`. */
static sem::IClass *wrapperClass(const facet::IRecognisers &rx, const sem::IExpr *e) {
    auto *call = const_cast<sem::ICall *>(dynamic_cast<const sem::ICall *>(unwrap(e)));
    sem::ITypeRef *t = call ? call->getClassType() : nullptr;
    if (!t) {
        return nullptr;
    }
    if (call->getName() == "get_type") {
        return t->getClassDecl();
    }
    std::string_view q = qnameOf(call);
    if (call->getName() == "get" && (q == "uvm_pkg::uvm_component_registry"
                                     || q == "uvm_pkg::uvm_object_registry")) {
        const sem::ITypeRef *arg = rx.typeArg(t, "T");
        return arg ? const_cast<sem::ITypeRef *>(arg)->getClassDecl() : nullptr;
    }
    return nullptr;
}

/** A FactoryOverride for one of the twelve override forms. */
static void overrideFacet(facet::IExtractContext &cx, const UvmCalls &uc,
                          const UvmCalls::Site &s) {
    const facet::IRecognisers &rx = cx.recognise();
    const std::string &name = s.call->getName();
    const auto &args = s.call->getArgs();
    std::string_view q = qnameOf(s.call);
    bool registry = endsWith(q, "_registry");
    bool component = q == "uvm_pkg::uvm_component";
    bool inst = name.find("_inst_") != std::string::npos;
    bool byName = endsWith(name, "_by_name") || (component && !endsWith(name, "_by_type"));
    auto arg = [&](size_t i) { return i < args.size() ? args[i].get() : nullptr; };
    // Argument positions of the original, the replacement and the path.
    const sem::IExpr *orig = nullptr, *repl, *path = nullptr;
    std::string cntxt;
    if (registry) {
        repl = arg(0);
        if (inst) {
            path = arg(1);
            cntxt = arg(2) ? cntxtOf(arg(2)) : "null";
        }
    } else if (component) {
        size_t o = inst ? 1 : 0;
        orig = arg(o); repl = arg(o+1);
        if (inst) {
            path = arg(0);
            const sem::IExpr *recv = s.call->getReceiver();
            cntxt = recv ? cntxtOf(recv) : "this";
        }
    } else {
        orig = arg(0); repl = arg(1);
        if (inst) {
            path = arg(2);
            cntxt = "null";
        }
    }
    // A type is a class (by type) or a name (by name); each gives the other
    // when it can: a name resolves to the one user class of that name.
    auto resolve = [&](const sem::IExpr *e, sem::IClass *&cls, std::string &nm) {
        if (!e) {
            return;
        }
        if (byName) {
            nm = rx.constString(e).value_or("");
            auto it = uc.classes.find(nm);
            if (it != uc.classes.end() && it->second.size() == 1) {
                cls = it->second[0];
            }
        } else if ((cls = wrapperClass(rx, e))) {
            nm = cls->getName();
        }
    };
    FactoryOverride *n = new FactoryOverride();
    sem::IClass *oc = nullptr, *rc = nullptr;
    std::string on, rn;
    if (registry) {
        const sem::ITypeRef *t = rx.typeArg(s.call->getClassType(), "T");
        if ((oc = t ? const_cast<sem::ITypeRef *>(t)->getClassDecl() : nullptr)) {
            on = oc->getName();
        }
    } else {
        resolve(orig, oc, on);
    }
    resolve(repl, rc, rn);
    n->setOriginal(oc); n->setOriginalName(on);
    n->setReplacement(rc); n->setReplacementName(rn);
    n->setKind(inst ? "inst" : "type");
    n->setInstPattern(inst ? (path ? rx.constString(path).value_or("*") : "*") : "");
    n->setCntxt(cntxt);
    n->setByName(byName);
    for (const std::string *nm : {&on, &rn}) {
        if (byName && !nm->empty() && !uc.names.count(*nm)) {
            n->setUnknownName(*nm);
            break;
        }
    }
    n->setOwner(s.owner);
    cx.build().add(n, s.call);
}

/** A SequenceStart for `seq.start(sqr, ...)`. */
static void startFacet(facet::IExtractContext &cx, const UvmCalls::Site &s) {
    const facet::IRecognisers &rx = cx.recognise();
    sem::ITypeRef *t = s.call->getReceiver()->getType();
    std::string sqr;
    if (!s.call->getArgs().empty()) {
        const sem::IExpr *a = unwrap(s.call->getArgs()[0].get());
        std::optional<std::string> path = rx.endpointPath(a);
        sqr = path ? *path : (cntxtOf(a) == "null" ? "null" : "");
    }
    SequenceStart *n = new SequenceStart();
    n->setSequence(t ? t->getClassDecl() : nullptr);
    n->setSequencer(sqr);
    n->setInPhase(s.method);
    n->setOwner(s.owner);
    cx.build().add(n, s.call);
}

/** A facet for each config_db call, factory override and sequence start of user code. */
static void extractCalls(facet::IExtractContext &cx) {
    UvmCalls uc;
    const_cast<sem::IDesign &>(cx.design()).accept(&uc);
    for (const UvmCalls::Site &s : uc.sites) {
        if (!cx.step()) {
            return;
        }
        switch (s.kind) {
        case UvmCalls::Kind::Config:   configFacet(cx, s); break;
        case UvmCalls::Kind::Override: overrideFacet(cx, uc, s); break;
        case UvmCalls::Kind::Start:    startFacet(cx, s); break;
        }
    }
    for (const UvmCalls::Field &f : uc.fields) {
        if (!cx.step()) {
            return;
        }
        if (!cx.index().derivesFrom(f.cls, "uvm_pkg::uvm_component")) {
            continue;   // only components apply config settings
        }
        ConfigGet *n = new ConfigGet();
        n->setField(f.var->getName()); n->setInstName(""); n->setCntxt("this");
        n->setValueType(f.var->getType()); n->setOwner(f.cls);
        n->setByFieldMacro(true);
        cx.build().add(n, f.at);
    }
}

//* CEL functions

namespace cel = svcheck::lint::cel;
namespace rf = svcheck::ast::reflect;

/** `text` against the whole of a uvm_config_db glob: `*` any run, `?` one character. */
static bool globMatch(std::string_view pat, std::string_view text) {
    size_t p = 0, t = 0, star = std::string_view::npos, mark = 0;
    while (t < text.size()) {
        if (p < pat.size() && (pat[p] == '?' || pat[p] == text[t])) {
            p++; t++;
        } else if (p < pat.size() && pat[p] == '*') {
            star = p++; mark = t;
        } else if (star != std::string_view::npos) {
            p = star + 1; t = ++mark;
        } else {
            return false;
        }
    }
    while (p < pat.size() && pat[p] == '*') {
        p++;
    }
    return p == pat.size();
}

/**
 * Whether a set's and a get's field names can name the same field: either
 * is a glob the other matches, or either is computed (empty).
 */
static bool fieldsPair(const std::string &a, const std::string &b) {
    return a.empty() || b.empty() || globMatch(a, b) || globMatch(b, a);
}

/**
 * The facets of kind `kind` (ConfigSet, ConfigGet) whose field pairs with
 * `field`, in the facet set `n` is in, in tree order.
 */
template <class T> static cel::Value pairedFacets(cel::CallArgs &c, const char *kind,
                                                  const std::string &field) {
    auto *ctx = dynamic_cast<const lint::run::Context *>(c.host);
    uint16_t cls;
    if (!ctx || !cel::lookupClass(kind, cls)) {
        return cel::Value::mkList({});
    }
    rf::Node at;
    at.kind = c[0].node.kind;
    at.ptr = c[0].node.ptr;
    std::vector<rf::Node> work{ctx->rootOf(at)};
    cel::ValueList out;
    uint64_t steps = 1;
    while (!work.empty()) {
        rf::Node n = work.back();
        work.pop_back();
        if (!n) {
            continue;
        }
        steps++;
        if (n.kind == cls && fieldsPair(static_cast<T *>(n.ptr)->getField(), field)) {
            cel::NodeRef r;
            r.kind = n.kind;
            r.ptr = n.ptr;
            out.push_back(cel::Value::mkNode(r));
        }
        std::vector<rf::Node> kids;
        lint::run::Walker::children(n, kids);
        work.insert(work.end(), kids.rbegin(), kids.rend());
    }
    c.steps = steps;
    return cel::Value::mkList(std::move(out));
}

static cel::Value configSetsImpl(cel::CallArgs &c) {
    uint16_t get;
    if (!cel::lookupClass("ConfigGet", get) || c[0].node.kind != get) {
        return cel::Value::mkList({});
    }
    return pairedFacets<IConfigSet>(c, "ConfigSet",
        static_cast<IConfigGet *>(c[0].node.ptr)->getField());
}

static cel::Value configGetsImpl(cel::CallArgs &c) {
    uint16_t set;
    if (!cel::lookupClass("ConfigSet", set) || c[0].node.kind != set) {
        return cel::Value::mkList({});
    }
    return pairedFacets<IConfigGet>(c, "ConfigGet",
        static_cast<IConfigSet *>(c[0].node.ptr)->getField());
}

static void uvmLib(cel::FunctionRegistry &r) {
    // The UVM kinds are known when the host's schema is installed; a registry
    // built without it (the engine's test hooks) types the lists as nodes.
    uint16_t k;
    bool kinds = cel::lookupClass("ConfigSet", k);
    r.add("config_sets_node",
        kinds ? "config_sets(node) -> list(ConfigSet)" : "config_sets(node) -> list(node)",
        &configSetsImpl,
        cel::Cost::Custom,
        "The `uvm_config_db` sets (`ConfigSet`) a get could read, by field name alone: either name is a "
        "glob (`*`, `?`) the other matches, or either is computed at run time (`field` "
        "empty). Scope (`cntxt`, `instName`) is not compared. "
        "`config_sets(node).size() == 0` on a `ConfigGet` says no set in the design can "
        "satisfy it. Empty for a node that is not a `ConfigGet`. One step per facet "
        "visited.")
        .nullable = true;
    r.add("config_gets_node",
        kinds ? "config_gets(node) -> list(ConfigGet)" : "config_gets(node) -> list(node)",
        &configGetsImpl,
        cel::Cost::Custom,
        "The `uvm_config_db` gets (`ConfigGet`) that could read a set, by field name alone, as "
        "`config_sets`: `config_gets(node).size() == 0` on a `ConfigSet` says no get in "
        "the design reads it. Empty for a node that is not a `ConfigSet`. One step per "
        "facet visited.")
        .nullable = true;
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

    void (*functions() const)(cel::FunctionRegistry &r) override { return &uvmLib; }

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
        // What each class's own build_phase makes, reached by a test or not.
        for (const sem::IClass *cls : work) {
            if (!types.count(cls)) {
                continue;
            }
            const sem::ISubroutine *bp = cx.recognise().bodyOf(cls, "build_phase");
            if (!bp || !declares(cls, bp)) {
                continue;
            }
            bool ok = forEachCreate(cx, bp, false, 0, [&](const CreateSite &c) {
                Creates *n = new Creates();
                n->setOwner(const_cast<sem::IClass *>(cls));
                n->setName(c.nameArg ? cx.recognise().constString(c.nameArg).value_or("") : "");
                n->setRequested(c.req);
                n->setByNew(c.by == facet::CreatedBy::New);
                n->setInLoop(c.inLoop);
                cx.build().add(n, c.site);
                std::vector<sem::IClass *> &parts = types[cls]->getParts();
                if (c.req && std::find(parts.begin(), parts.end(), c.req) == parts.end()) {
                    parts.push_back(c.req);
                }
                return true;
            }, [](sem::IExpr *) {});
            if (!ok) {
                return;
            }
        }
        extractCalls(cx);
    }
};

static const bool s_registered = facet::registerMethodology(new UvmMethodology());

} // namespace uvm
} // namespace svcheck
