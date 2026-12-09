/*
 * Registry.cpp -- the methodology modules compiled into this process.
 */
#include "svcheck/facet/Registry.h"

namespace svcheck {
namespace facet {

static std::vector<const IMethodology *> &modules() {
    static std::vector<const IMethodology *> s;
    return s;
}

bool registerMethodology(const IMethodology *m) {
    if (!m || m->info().apiVersion != kApiVersion || findMethodology(m->info().name))
        return false;
    modules().push_back(m);
    return true;
}

const std::vector<const IMethodology *> &methodologies() {
    return modules();
}

const IMethodology *findMethodology(std::string_view name) {
    for (const IMethodology *m : modules())
        if (name == m->info().name)
            return m;
    return nullptr;
}

} // namespace facet
} // namespace svcheck
