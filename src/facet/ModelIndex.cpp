/*
 * ModelIndex.cpp -- one walk over the model fills the lookups.
 */
#include "svcheck/facet/ModelIndex.h"
#include "sem/impl/VisitorBase.h"
#include "svcheck/sem/IPackage.h"

namespace svcheck {
namespace facet {

namespace {
const std::vector<const sem::IClass *> kNoClasses;
const std::vector<const sem::ICall *> kNoCalls;
} // namespace

/** Records classes, bases and calls; `m_lib` is the innermost declaration's inLibrary. */
class ModelIndexBuilder : public sem::VisitorBase {
public:
    explicit ModelIndexBuilder(ModelIndex &ix) : m_ix(ix) { }

    void visitPackage(sem::IPackage *i) override { scoped(i, [&] { VisitorBase::visitPackage(i); }); }

    void visitSubroutine(sem::ISubroutine *i) override {
        scoped(i, [&] { VisitorBase::visitSubroutine(i); });
    }

    void visitClass(sem::IClass *i) override {
        if (!m_ix.m_library.emplace(i, i->getInLibrary()).second) {
            return;     // reached again (through a type reference)
        }
        m_ix.m_classes.emplace(i->getQname(), i);
        if (i->getBase()) {
            m_ix.m_subclasses[i->getBase()].push_back(i);
        }
        scoped(i, [&] { VisitorBase::visitClass(i); });
    }

    void visitCall(sem::ICall *i) override {
        if (!m_lib && i->getSubroutine()) {
            m_ix.m_calls[i->getSubroutine()].push_back(i);
        }
        VisitorBase::visitCall(i);
    }

private:
    template <class D, class F> void scoped(D *d, F f) {
        bool outer = m_lib;
        m_lib = d->getInLibrary();
        m_ix.m_library.emplace(d, m_lib);
        f();
        m_lib = outer;
    }

    ModelIndex  &m_ix;
    bool        m_lib = false;
};

ModelIndex::ModelIndex(sem::IDesign *design) {
    ModelIndexBuilder b(*this);
    design->accept(&b);
}

const sem::IClass *ModelIndex::classByName(std::string_view qname) const {
    auto it = m_classes.find(std::string(qname));
    return it == m_classes.end() ? nullptr : it->second;
}

const std::vector<const sem::IClass *> &ModelIndex::subclasses(const sem::IClass *cls) const {
    auto it = m_subclasses.find(cls);
    return it == m_subclasses.end() ? kNoClasses : it->second;
}

bool ModelIndex::derivesFrom(const sem::IClass *cls, std::string_view qname) const {
    // A cycle is a compile error; the bound only guards a bad model.
    for (int n=0; cls && n<1024; n++) {
        if (cls->getQname() == qname) {
            return true;
        }
        cls = const_cast<sem::IClass *>(cls)->getBase();
    }
    return false;
}

const std::vector<const sem::ICall *> &ModelIndex::callsTo(const sem::ISubroutine *sub) const {
    auto it = m_calls.find(sub);
    return it == m_calls.end() ? kNoCalls : it->second;
}

bool ModelIndex::isLibrary(const sem::ISemNode *n) const {
    auto it = m_library.find(n);
    return it != m_library.end() && it->second;
}

} // namespace facet
} // namespace svcheck
