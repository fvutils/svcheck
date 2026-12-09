/*
 * Recognisers.h -- the core's IRecognisers.
 */
#pragma once
#include "svcheck/facet/IModelIndex.h"
#include "svcheck/facet/IRecognisers.h"

namespace svcheck {
namespace facet {

class Recognisers : public IRecognisers {
public:
    /** `index` tells class members from locals; it must outlive this. */
    explicit Recognisers(const IModelIndex &index) : m_index(index) { }

    /** Also true for a call to an override of `cls::method`. */
    bool callTo(const sem::ICall *call, std::string_view cls,
                std::string_view method) const override;
    const sem::ITypeRef *typeArg(const sem::ITypeRef *t, std::string_view param) const override;
    std::optional<std::string> constString(const sem::IExpr *e) const override;
    std::optional<int64_t> constInt(const sem::IExpr *e) const override;
    /** Implicit (`env.agt`) and explicit (`this.env.agt`) `this`; nothing from a local. */
    std::optional<std::string> endpointPath(const sem::IExpr *e) const override;
    /** Skips pure virtual declarations. */
    const sem::ISubroutine *bodyOf(const sem::IClass *cls, std::string_view method) const override;
    /** Pre-order: a block, if, case or loop comes before the statements it holds. */
    std::vector<StmtSite> statementsIn(const sem::ISubroutine *sub) const override;
    std::string_view macroOf(const sem::ISemNode *n) const override;

private:
    const IModelIndex &m_index;
};

} // namespace facet
} // namespace svcheck
