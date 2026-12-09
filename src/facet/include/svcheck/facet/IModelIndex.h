/*
 * IModelIndex.h -- lookups over one design's model for a level-1 extractor
 * (svcheck-methodology-api §5; svcheck-plan P2.7a).
 *
 * Built once per design by the core and shared by every module. Model
 * headers only: no slang, no engine internals.
 */
#pragma once
#include <string_view>
#include <vector>
#include "svcheck/sem/IClass.h"
#include "svcheck/sem/ICall.h"
#include "svcheck/sem/ISemNode.h"
#include "svcheck/sem/ISubroutine.h"

namespace svcheck {
namespace facet {

class IModelIndex {
public:
    virtual ~IModelIndex() = default;

    /** The class with qualified name `qname` (`uvm_pkg::uvm_component`), or null. */
    virtual const sem::IClass *classByName(std::string_view qname) const = 0;

    /** The classes whose base is `cls`, directly. */
    virtual const std::vector<const sem::IClass *> &subclasses(const sem::IClass *cls) const = 0;

    /** Whether `cls` is the class `qname` or derives from it. */
    virtual bool derivesFrom(const sem::IClass *cls, std::string_view qname) const = 0;

    /** The calls whose callee is `sub`, in user code. */
    virtual const std::vector<const sem::ICall *> &callsTo(const sem::ISubroutine *sub) const = 0;

    /** Whether `n` is library code (lowered as declarations only). */
    virtual bool isLibrary(const sem::ISemNode *n) const = 0;
};

} // namespace facet
} // namespace svcheck
