/*
 * Extract.cpp -- the extract phase (Extract.h).
 */
#include <cstring>
#include <memory>
#include "svcheck/facet/Extract.h"
#include "svcheck/facet/FacetBuilder.h"
#include "svcheck/facet/ModelIndex.h"
#include "svcheck/facet/Recognisers.h"

namespace svcheck {
namespace facet {

namespace {

class ExtractContext : public IExtractContext {
public:
    ExtractContext(const sem::IDesign &design, const ModelIndex &index,
            const Recognisers &recognise, const std::vector<Extracted> &done,
            Extracted &out, uint64_t budget)
        : m_design(design), m_index(index), m_recognise(recognise), m_done(done),
          m_out(out), m_budget(budget), m_builder(out.module->info().name) { }

    const sem::IDesign &design() const override { return m_design; }
    const IModelIndex &index() const override { return m_index; }
    const IRecognisers &recognise() const override { return m_recognise; }
    IFacetBuilder &build() override { return m_builder; }

    const IFacetSet *facets(const char *module) const override {
        for (const Extracted &e : m_done)
            if (std::strcmp(e.module->info().name, module) == 0)
                return e.set.get();
        return nullptr;
    }

    bool step(uint64_t n) override {
        m_out.steps += n;
        if (m_out.steps > m_budget)
            m_out.exhausted = true;
        return !m_out.exhausted;
    }

    FacetBuilder &builder() { return m_builder; }

private:
    const sem::IDesign          &m_design;
    const ModelIndex            &m_index;
    const Recognisers           &m_recognise;
    const std::vector<Extracted> &m_done;
    Extracted                   &m_out;
    uint64_t                    m_budget;
    FacetBuilder                m_builder;
};

// `m` after its dependencies, each once; a cycle is broken where it closes.
void order(const IMethodology *m, const std::vector<const IMethodology *> &modules,
        std::vector<const IMethodology *> &out, std::vector<const IMethodology *> &visiting) {
    for (const IMethodology *x : out)
        if (x == m)
            return;
    for (const IMethodology *x : visiting)
        if (x == m)
            return;
    visiting.push_back(m);
    for (const char *dep : m->info().depends)
        for (const IMethodology *x : modules)
            if (std::strcmp(x->info().name, dep) == 0)
                order(x, modules, out, visiting);
    visiting.pop_back();
    out.push_back(m);
}

} // namespace

std::vector<Extracted> extractFacets(sem::IDesign *design,
        const std::vector<const IMethodology *> &modules, uint64_t budget) {
    std::vector<Extracted> out;
    if (!design || modules.empty())
        return out;
    std::vector<const IMethodology *> sorted, visiting;
    for (const IMethodology *m : modules)
        order(m, modules, sorted, visiting);

    std::unique_ptr<ModelIndex> index;
    std::unique_ptr<Recognisers> recognise;
    out.reserve(sorted.size());
    for (const IMethodology *m : sorted) {
        Extracted e;
        e.module = m;
        e.detection = m->detect(*design);
        if (e.detection.present) {
            if (!index) {
                index.reset(new ModelIndex(design));
                recognise.reset(new Recognisers(*index));
            }
            ExtractContext cx(*design, *index, *recognise, out, e, budget);
            m->extract(cx);
            e.set = cx.builder().take();
        }
        out.push_back(std::move(e));
    }
    return out;
}

} // namespace facet
} // namespace svcheck
