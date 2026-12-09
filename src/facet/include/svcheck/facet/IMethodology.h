/*
 * IMethodology.h -- a methodology module and what it gets per design
 * (svcheck-methodology-api §5; svcheck-plan P2.7a).
 *
 * The headers under svcheck/facet/ are what a module is written against:
 * the model's and the facets' interfaces, never slang or engine internals.
 * Names are provisional (MR-1: kApiVersion changes when they do).
 */
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "svcheck/facet/IFacetBuilder.h"
#include "svcheck/facet/IFacetSet.h"
#include "svcheck/facet/IModelIndex.h"
#include "svcheck/facet/IRecognisers.h"
#include "svcheck/sem/IDecl.h"
#include "svcheck/sem/IDesign.h"

namespace svcheck {
namespace ast { namespace reflect { struct Schema; struct Node; } }
namespace lint { namespace cel { class FunctionRegistry; } }
namespace facet {

constexpr uint32_t kApiVersion = 1;

struct ModuleInfo {
    const char *name;           // "uvm", "fw": the layer, the scope `facet:<name>`, the CLI name
    const char *summary;
    uint32_t    apiVersion;     // kApiVersion the module was built against
    uint32_t    schemaVersion;  // its layer's version
    std::vector<const char *> depends;  // modules whose layers and facets it reads (`requires`)
};

/** Whether a module applies to a design, and where. */
struct Detection {
    bool present = false;                    // e.g. user code imports uvm_pkg
    std::vector<const sem::IDecl *> scope;   // packages / classes it applies to
    std::string evidence;                    // for --explain
};

/** What a level-1 extractor gets: the model, lookups, recognisers, the builder, a budget. */
class IExtractContext {
public:
    virtual ~IExtractContext() = default;
    virtual const sem::IDesign &design() const = 0;
    virtual const IModelIndex &index() const = 0;
    virtual const IRecognisers &recognise() const = 0;
    virtual IFacetBuilder &build() = 0;
    /** A required module's facets, or null when it found nothing. */
    virtual const IFacetSet *facets(const char *module) const = 0;
    /** Spends `n` of the budget; false: stop, and record Havoc{Budget}. */
    virtual bool step(uint64_t n = 1) = 0;
};

/**
 * A module's own facet kinds: a layer generated in namespace `ns`
 * (scripts/gen_sem_model.py -nopyext) whose classes derive from
 * facet::FacetNode. `classify` is its classify(facet::IFacetNode *): kind 0
 * for a node not of its kinds. Built with IFacetBuilder::add.
 */
struct ModuleLayer {
    const char                  *ns;
    const ast::reflect::Schema  *schema;
    ast::reflect::Node          (*classify)(void *root);
};

class IMethodology {
public:
    virtual ~IMethodology() = default;
    virtual const ModuleInfo &info() const = 0;

    /** The module's own layer, or null when it has only core kinds. */
    virtual const ModuleLayer *layer() const { return nullptr; }

    /**
     * Registers the module's CEL functions (cel::addHostLib; each is tagged
     * with the module, so a rule calling one needs it), or null for none.
     */
    virtual void (*functions() const)(lint::cel::FunctionRegistry &r) { return nullptr; }

    virtual Detection detect(const sem::IDesign &d) const = 0;
    /** Level 1: per-type facets, into cx.build(). */
    virtual void extract(IExtractContext &cx) const = 0;
};

} // namespace facet
} // namespace svcheck
