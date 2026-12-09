/*
 * FacetBuilder.h -- the core's IFacetBuilder: makes facet nodes with the
 * generated factory, keys them (MR-9) and keeps them in one FacetSet.
 */
#pragma once
#include <map>
#include <string>
#include "svcheck/facet/IFacetBuilder.h"

namespace svcheck {
namespace facet {

class FacetBuilder : public IFacetBuilder {
public:
    /** Starts a set for module `methodology` at `level`. */
    FacetBuilder(std::string_view methodology, int32_t level = 1);

    IFacetSet *set() override { return m_set.get(); }
    /** Hands the set to the caller; the builder is then spent. */
    IFacetSetUP take() { return std::move(m_set); }

    IComponentType *componentType(const sem::IClass *cls) override;
    IEndpointDecl *endpoint(IComponentType *owner, const sem::IDecl *member,
                            EndpointRole role, std::string_view link) override;
    IConnection *connection(IComponentType *owner, std::string_view source,
                            std::string_view target, ConnectionKind kind,
                            const sem::ICall *site) override;
    IBinding *binding(std::string_view endpoint, const sem::IDecl *rtl,
                      BindingVia via, const sem::ISemNode *site) override;
    IRoot *root(std::string_view name, const sem::IDecl *top) override;
    IInstance *instance(IRoot *root, IInstance *parent, std::string_view name,
                        IComponentType *type, CreatedBy by, const sem::IExpr *site) override;
    IHavoc *havoc(IRoot *root, HavocKind kind, const sem::ISemNode *site) override;
    IFacetNode *add(IFacetNode *n, const sem::ISemNode *at) override;

private:
    /** `base`, or `base#<n>` for its n-th repeat (n from 1), so keys stay unique. */
    std::string unique(std::string base);

    IFacetSetUP                                         m_set;
    std::map<const sem::IClass *, IComponentType *>     m_types;
    std::map<std::string, int>                          m_keys;
};

} // namespace facet
} // namespace svcheck
