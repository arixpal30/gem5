#include "cpu/valuepred/valuepred_unit.hh"

#include "base/logging.hh"
#include "base/stats/units.hh"
#include "cpu/base.hh"

namespace gem5
{

namespace valuepred
{

VPUnit::VPUnit(const Params &params)
    : SimObject(params), numThreads(params.numThreads), stats(this)
{}

void
VPUnit::bindCPU(const BaseCPU *cpu, unsigned cpu_num_threads)
{
    // CPU switching switches every old CPU out before any new CPU takes
    // over, so a legitimate handoff never sees a running previous user.
    fatal_if(activeCPU && activeCPU != cpu && !activeCPU->switchedOut(),
             "Value predictor %s is used by both %s and %s while both are "
             "running; give each running CPU its own predictor.",
             name(), activeCPU->name(), cpu->name());
    fatal_if(cpu_num_threads > numThreads,
             "Value predictor %s supports %u threads but CPU %s has %u.",
             name(), numThreads, cpu->name(), cpu_num_threads);

    activeCPU = cpu;

    // A previous user may have left in-flight state (e.g. a squash
    // boundary in its own sequence number space); nothing is in flight
    // now, so start clean.
    resetInflightState();
}

VPUnit::ValuePredUnitStats::ValuePredUnitStats(VPUnit *vp)
    : statistics::Group(vp),
      ADD_STAT(VPcorrected, statistics::units::Count::get(),
               "number of correct value predictions"),
      ADD_STAT(VPpredicted, statistics::units::Count::get(),
               "number of value predictions used speculatively"),
      ADD_STAT(VPaccuracy, statistics::units::Ratio::get(),
               "the accuracy of the value predictor",
               VPcorrected / VPpredicted),
      ADD_STAT(VPsupported, statistics::units::Count::get(),
               "number of committed instructions eligible for value "
               "prediction"),
      ADD_STAT(VPcoverage, statistics::units::Ratio::get(),
               "the coverage of the value predictor",
               VPpredicted / VPsupported)
{}

} // namespace valuepred

} // namespace gem5
