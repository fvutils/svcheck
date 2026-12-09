/*
 * ModelIndex.h -- the core's IModelIndex, built once per design.
 */
#pragma once
#include <string>
#include <unordered_map>
#include "svcheck/facet/IModelIndex.h"
#include "svcheck/sem/IDesign.h"

namespace svcheck {
namespace facet {

class ModelIndex : public IModelIndex {
public:
    /** Indexes `design`, which must outlive the index. */
    explicit ModelIndex(sem::IDesign *design);

    const sem::IClass *classByName(std::string_view qname) const override;
    const std::vector<const sem::IClass *> &subclasses(const sem::IClass *cls) const override;
    bool derivesFrom(const sem::IClass *cls, std::string_view qname) const override;
    const std::vector<const sem::ICall *> &callsTo(const sem::ISubroutine *sub) const override;
    /** Declarations only (classes, packages, subroutines); false for other nodes. */
    bool isLibrary(const sem::ISemNode *n) const override;

private:
    friend class ModelIndexBuilder;
    std::unordered_map<std::string, const sem::IClass *>                        m_classes;
    std::unordered_map<const sem::IClass *, std::vector<const sem::IClass *>>    m_subclasses;
    std::unordered_map<const sem::ISubroutine *, std::vector<const sem::ICall *>> m_calls;
    std::unordered_map<const sem::ISemNode *, bool>                             m_library;
};

} // namespace facet
} // namespace svcheck
