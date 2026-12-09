/*
 * IRecognisers.h -- the shared primitives level-1 extractors are written
 * with, so modules stay short (svcheck-methodology-api §5).
 */
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "svcheck/sem/ICall.h"
#include "svcheck/sem/IClass.h"
#include "svcheck/sem/IExpr.h"
#include "svcheck/sem/IStmt.h"
#include "svcheck/sem/ISubroutine.h"
#include "svcheck/sem/ITypeRef.h"

namespace svcheck {
namespace facet {

/** A statement of a subroutine, with how often and whether it runs. */
struct StmtSite {
    const sem::IStmt *stmt = nullptr;
    bool conditional = false;   // under an if, case or loop condition
    bool inLoop = false;        // may run more than once
};

class IRecognisers {
public:
    virtual ~IRecognisers() = default;

    /** Whether `call`'s callee is `method` declared in class `cls` (qualified or not). */
    virtual bool callTo(const sem::ICall *call, std::string_view cls,
                        std::string_view method) const = 0;

    /** A specialisation's type parameter `param`, or null. */
    virtual const sem::ITypeRef *typeArg(const sem::ITypeRef *t, std::string_view param) const = 0;

    /** `e`'s value when it is a constant string or integer, as the CEL functions. */
    virtual std::optional<std::string> constString(const sem::IExpr *e) const = 0;
    virtual std::optional<int64_t> constInt(const sem::IExpr *e) const = 0;

    /** A member-access chain from `this` as a path (`env.agt.mon.ap`), or nothing. */
    virtual std::optional<std::string> endpointPath(const sem::IExpr *e) const = 0;

    /** The nearest definition of `method` in `cls`'s class chain, or null. */
    virtual const sem::ISubroutine *bodyOf(const sem::IClass *cls, std::string_view method) const = 0;

    /** The statements of `sub`, in order, nested ones included. */
    virtual std::vector<StmtSite> statementsIn(const sem::ISubroutine *sub) const = 0;

    /** The outermost macro whose expansion made `n`; empty when written out. */
    virtual std::string_view macroOf(const sem::ISemNode *n) const = 0;
};

} // namespace facet
} // namespace svcheck
