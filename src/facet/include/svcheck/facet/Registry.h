/*
 * Registry.h -- the methodology modules compiled into this process
 * (svcheck-methodology-api §6).
 *
 * Registration is explicit (a static library's self-registering globals
 * are dropped by the linker): the host calls each module's register
 * function at start-up, before the schema is installed.
 */
#pragma once
#include <string_view>
#include <vector>
#include "svcheck/facet/IMethodology.h"

namespace svcheck {
namespace facet {

/** Adds `m` (not owned; must outlive the process's runs). False if its name is taken
 *  or it was built against another kApiVersion. */
bool registerMethodology(const IMethodology *m);

/** The registered modules, in registration order. */
const std::vector<const IMethodology *> &methodologies();

/** The module named `name`, or null. */
const IMethodology *findMethodology(std::string_view name);

} // namespace facet
} // namespace svcheck
