/*
 * Extract.h -- the extract phase: level-1 facets of a design, per module
 * (svcheck-methodology-api "When facets are built"; svcheck-plan P2.7a).
 *
 * Runs after lowering and before classify. One model index and one set of
 * recognisers serve every module; each module gets its own builder and
 * budget. A module whose detect() is not present yields no set.
 */
#pragma once
#include <cstdint>
#include <vector>
#include "svcheck/facet/IMethodology.h"

namespace svcheck {
namespace facet {

/** What one module found: its detection and, when present, its facets. */
struct Extracted {
    const IMethodology  *module = nullptr;
    Detection           detection;
    IFacetSetUP         set;        // null when the module is not present
    uint64_t            steps = 0;  // budget spent
    bool                exhausted = false;
};

/** Steps a module may spend (IExtractContext::step) before it must stop. */
constexpr uint64_t kDefaultBudget = 50000000;

/**
 * Extracts `modules` from `design`, each after the modules it depends on
 * (ModuleInfo::depends; a dependency not in `modules` reads as absent).
 * Builds nothing, and costs nothing, when `modules` is empty.
 */
std::vector<Extracted> extractFacets(sem::IDesign *design,
    const std::vector<const IMethodology *> &modules, uint64_t budget = kDefaultBudget);

} // namespace facet
} // namespace svcheck
