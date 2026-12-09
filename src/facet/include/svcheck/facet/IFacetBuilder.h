/*
 * IFacetBuilder.h -- how an extractor makes core facets
 * (svcheck-methodology-api §5).
 *
 * Every node made is owned by the module's FacetSet and keyed (MR-9); the
 * model nodes passed in are the design's, read-only. A module's own kinds
 * are made with its layer's factory and added with `add`.
 */
#pragma once
#include <string_view>
#include "svcheck/facet/BindingVia.h"
#include "svcheck/facet/ConnectionKind.h"
#include "svcheck/facet/CreatedBy.h"
#include "svcheck/facet/EndpointRole.h"
#include "svcheck/facet/HavocKind.h"
#include "svcheck/facet/IBinding.h"
#include "svcheck/facet/IComponentType.h"
#include "svcheck/facet/IConnection.h"
#include "svcheck/facet/IEndpointDecl.h"
#include "svcheck/facet/IFacetSet.h"
#include "svcheck/facet/IHavoc.h"
#include "svcheck/facet/IInstance.h"
#include "svcheck/facet/IRoot.h"
#include "svcheck/sem/ICall.h"
#include "svcheck/sem/IClass.h"
#include "svcheck/sem/IDecl.h"
#include "svcheck/sem/IExpr.h"
#include "svcheck/sem/ISemNode.h"

namespace svcheck {
namespace facet {

class IFacetBuilder {
public:
    virtual ~IFacetBuilder() = default;

    /** The set being built. */
    virtual IFacetSet *set() = 0;

    /** The component type of `cls`, made on first use. */
    virtual IComponentType *componentType(const sem::IClass *cls) = 0;

    virtual IEndpointDecl *endpoint(IComponentType *owner, const sem::IDecl *member,
                                    EndpointRole role, std::string_view link) = 0;

    virtual IConnection *connection(IComponentType *owner, std::string_view source,
                                    std::string_view target, ConnectionKind kind,
                                    const sem::ICall *site) = 0;

    virtual IBinding *binding(std::string_view endpoint, const sem::IDecl *rtl,
                              BindingVia via, const sem::ISemNode *site) = 0;

    virtual IRoot *root(std::string_view name, const sem::IDecl *top) = 0;

    /** An instance; `parent` null for one directly under `root`. */
    virtual IInstance *instance(IRoot *root, IInstance *parent, std::string_view name,
                                IComponentType *type, CreatedBy by, const sem::IExpr *site) = 0;

    /** Records where the extractor stopped knowing; marks `root` incomplete. */
    virtual IHavoc *havoc(IRoot *root, HavocKind kind, const sem::ISemNode *site) = 0;

    /** Takes a module kind made with the module's factory; keys it. */
    virtual IFacetNode *add(IFacetNode *n, const sem::ISemNode *at) = 0;
};

} // namespace facet
} // namespace svcheck
