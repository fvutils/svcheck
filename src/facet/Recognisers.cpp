/*
 * Recognisers.cpp -- the shared primitives of level-1 extractors.
 */
#include "svcheck/facet/Recognisers.h"
#include "svcheck/sem/IBlock.h"
#include "svcheck/sem/ICase.h"
#include "svcheck/sem/ICaseItem.h"
#include "svcheck/sem/IIf.h"
#include "svcheck/sem/ILoop.h"
#include "svcheck/sem/IMemberAccess.h"
#include "svcheck/sem/INamedValue.h"
#include "svcheck/sem/ITimed.h"
#include "svcheck/sem/IVariable.h"

namespace svcheck {
namespace facet {

namespace {

/** The scope part of a qualified name (`p::c` of `p::c::f`); empty when unqualified. */
std::string_view scopeOf(std::string_view qname) {
    size_t i = qname.rfind("::");
    return i == std::string_view::npos ? std::string_view() : qname.substr(0, i);
}

/** Whether `qname` is `name` or ends in `::name`. */
bool namesClass(std::string_view qname, std::string_view name) {
    if (qname == name) {
        return true;
    }
    return qname.size() > name.size() + 2 && qname.ends_with(name)
           && qname.substr(qname.size() - name.size() - 2, 2) == "::";
}

void collect(const sem::IStmt *s, bool cond, bool loop, std::vector<StmtSite> &out) {
    if (!s) {
        return;
    }
    out.push_back({s, cond, loop});
    if (auto *b = dynamic_cast<const sem::IBlock *>(s)) {
        for (auto &c : b->getStmts()) {
            collect(c.get(), cond, loop, out);
        }
    } else if (auto *i = dynamic_cast<const sem::IIf *>(s)) {
        collect(i->getIfTrue(), true, loop, out);
        collect(i->getIfFalse(), true, loop, out);
    } else if (auto *c = dynamic_cast<const sem::ICase *>(s)) {
        for (auto &it : c->getItems()) {
            collect(it->getBody(), true, loop, out);
        }
        collect(c->getDefaultCase(), true, loop, out);
    } else if (auto *l = dynamic_cast<const sem::ILoop *>(s)) {
        // A loop body may run any number of times, none included.
        collect(l->getBody(), true, true, out);
    } else if (auto *t = dynamic_cast<const sem::ITimed *>(s)) {
        collect(t->getBody(), cond, loop, out);
    }
}

} // namespace

bool Recognisers::callTo(const sem::ICall *call, std::string_view cls,
                         std::string_view method) const {
    auto *sub = call ? const_cast<sem::ICall *>(call)->getSubroutine() : nullptr;
    if (!sub || sub->getName() != method) {
        return false;
    }
    for (; sub; sub = sub->getOverrides()) {
        if (namesClass(scopeOf(sub->getQname()), cls)) {
            return true;
        }
    }
    return false;
}

const sem::ITypeRef *Recognisers::typeArg(const sem::ITypeRef *t, std::string_view param) const {
    auto *cls = t ? const_cast<sem::ITypeRef *>(t)->getClassDecl() : nullptr;
    if (!cls) {
        return nullptr;
    }
    const auto &params = cls->getParams();
    const auto &args = t->getArgs();
    for (size_t i = 0; i < params.size() && i < args.size(); i++) {
        if (params[i] == param) {
            return args[i];
        }
    }
    return nullptr;
}

std::optional<std::string> Recognisers::constString(const sem::IExpr *e) const {
    if (e && e->getConstKind() == sem::ConstKind::String) {
        return e->getConstString();
    }
    return std::nullopt;
}

std::optional<int64_t> Recognisers::constInt(const sem::IExpr *e) const {
    if (e && e->getConstKind() == sem::ConstKind::Int) {
        return e->getConstInt();
    }
    return std::nullopt;
}

std::optional<std::string> Recognisers::endpointPath(const sem::IExpr *e) const {
    std::vector<std::string_view> parts;
    while (auto *m = dynamic_cast<const sem::IMemberAccess *>(e)) {
        parts.push_back(m->getMember());
        e = m->getValue();
    }
    auto *nv = dynamic_cast<const sem::INamedValue *>(e);
    if (!nv) {
        return std::nullopt;
    }
    if (nv->getName() != "this") {
        // An implicit `this`: the first name must be an instance member of a class.
        auto *v = dynamic_cast<const sem::IVariable *>(const_cast<sem::INamedValue *>(nv)->getDecl());
        if (!v || v->getIsStatic() || !m_index.classByName(scopeOf(v->getQname()))) {
            return std::nullopt;
        }
        parts.push_back(nv->getName());
    }
    if (parts.empty()) {
        return std::nullopt;
    }
    std::string path;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        if (!path.empty()) {
            path += '.';
        }
        path += *it;
    }
    return path;
}

const sem::ISubroutine *Recognisers::bodyOf(const sem::IClass *cls, std::string_view method) const {
    for (auto *c = const_cast<sem::IClass *>(cls); c; c = c->getBase()) {
        for (auto &m : c->getMembers()) {
            auto *s = dynamic_cast<const sem::ISubroutine *>(m.get());
            if (s && s->getName() == method && !s->getIsPure()) {
                return s;
            }
        }
    }
    return nullptr;
}

std::vector<StmtSite> Recognisers::statementsIn(const sem::ISubroutine *sub) const {
    std::vector<StmtSite> out;
    if (sub) {
        collect(sub->getBody(), false, false, out);
    }
    return out;
}

std::string_view Recognisers::macroOf(const sem::ISemNode *n) const {
    // Lowering records the outermost expansion (host::Sources::macroOf).
    return n ? std::string_view(n->getMacro()) : std::string_view();
}

} // namespace facet
} // namespace svcheck
