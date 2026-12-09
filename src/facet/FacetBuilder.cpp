/*
 * FacetBuilder.cpp -- keys (MR-9): a type by its class, an endpoint by its
 * type and member, an edge by its owner and endpoints, an instance by its
 * root and path, a havoc site by its root and ordinal.
 */
#include "svcheck/facet/FacetBuilder.h"
#include "Factory.h"

namespace svcheck {
namespace facet {

namespace {

template <class T> T *mutate(const T *p) { return const_cast<T *>(p); }

IFactory *factory() { return Factory::inst(); }

} // namespace

FacetBuilder::FacetBuilder(std::string_view methodology, int32_t level)
    : m_set(factory()->mkFacetSet()) {
    m_set->setMethodology(std::string(methodology));
    m_set->setLevel(level);
    m_set->setKey(unique("set:" + std::string(methodology)));
}

std::string FacetBuilder::unique(std::string base) {
    int n = m_keys[base]++;
    return n ? base + "#" + std::to_string(n) : base;
}

IComponentType *FacetBuilder::componentType(const sem::IClass *cls) {
    auto it = m_types.find(cls);
    if (it != m_types.end()) {
        return it->second;
    }
    IComponentType *t = factory()->mkComponentType();
    t->setCls(mutate(cls));
    t->setAt(mutate(cls));
    t->setKey(unique("type:" + cls->getQname()));
    m_set->getTypes().push_back(IComponentTypeUP(t));
    m_types.emplace(cls, t);
    return t;
}

IEndpointDecl *FacetBuilder::endpoint(IComponentType *owner, const sem::IDecl *member,
                                      EndpointRole role, std::string_view link) {
    IEndpointDecl *e = factory()->mkEndpointDecl();
    e->setMember(mutate(member));
    e->setRole(role);
    e->setLink(std::string(link));
    e->setAt(mutate(member));
    e->setKey(unique("ep:" + owner->getCls()->getQname() + "." + member->getName()));
    owner->getEndpoints().push_back(IEndpointDeclUP(e));
    return e;
}

IConnection *FacetBuilder::connection(IComponentType *owner, std::string_view source,
                                      std::string_view target, ConnectionKind kind,
                                      const sem::ICall *site) {
    IConnection *c = factory()->mkConnection();
    c->setOwner(owner);
    c->setSource(std::string(source));
    c->setTarget(std::string(target));
    c->setKind(kind);
    c->setSite(mutate(site));
    c->setAt(mutate(site));
    c->setKey(unique("conn:" + owner->getCls()->getQname() + ":" + std::string(source)
        + "->" + std::string(target)));
    m_set->getConnections().push_back(IConnectionUP(c));
    return c;
}

IBinding *FacetBuilder::binding(std::string_view endpoint, const sem::IDecl *rtl,
                                BindingVia via, const sem::ISemNode *site) {
    IBinding *b = factory()->mkBinding();
    b->setEndpoint(std::string(endpoint));
    b->setRtl(mutate(rtl));
    b->setVia(via);
    b->setSite(mutate(site));
    b->setAt(mutate(site));
    b->setKey(unique("bind:" + std::string(endpoint)));
    m_set->getBindings().push_back(IBindingUP(b));
    return b;
}

IRoot *FacetBuilder::root(std::string_view name, const sem::IDecl *top) {
    IRoot *r = factory()->mkRoot();
    r->setName(std::string(name));
    r->setTop(mutate(top));
    r->setAt(mutate(top));
    r->setKey(unique("root:" + std::string(name)));
    m_set->getRoots().push_back(IRootUP(r));
    return r;
}

IInstance *FacetBuilder::instance(IRoot *root, IInstance *parent, std::string_view name,
                                  IComponentType *type, CreatedBy by, const sem::IExpr *site) {
    IInstance *i = factory()->mkInstance();
    std::string path = parent ? parent->getPath() + "." + std::string(name) : std::string(name);
    i->setName(std::string(name));
    i->setPath(path);
    i->setType(type);
    i->setParent(parent);
    i->setCreatedBy(by);
    i->setSite(mutate(site));
    i->setAt(mutate(site));
    i->setKey(unique("inst:" + root->getName() + ":" + path));
    if (parent) {
        parent->getChildren().push_back(i);
    }
    root->getInstances().push_back(IInstanceUP(i));
    return i;
}

IHavoc *FacetBuilder::havoc(IRoot *root, HavocKind kind, const sem::ISemNode *site) {
    IHavoc *h = factory()->mkHavoc();
    h->setKind(kind);
    h->setAt(mutate(site));
    h->setKey(unique("havoc:" + root->getName()));
    root->setComplete(false);
    root->getHavoc().push_back(IHavocUP(h));
    return h;
}

IFacetNode *FacetBuilder::add(IFacetNode *n, const sem::ISemNode *at) {
    n->setAt(mutate(at));
    n->setKey(unique(n->getKey().empty() ? std::string("node") : n->getKey()));
    m_set->getNodes().push_back(IFacetNodeUP(n));
    return n;
}

} // namespace facet
} // namespace svcheck
