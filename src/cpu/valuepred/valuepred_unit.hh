#ifndef __CPU_VALUEPRED_VALUEPRED_UNIT_HH__
#define __CPU_VALUEPRED_VALUEPRED_UNIT_HH__

#include "base/statistics.hh"
#include "base/types.hh"
#include "cpu/inst_seq.hh"
#include "cpu/valuepred/valuepred_metadata.hh"
#include "enums/ValuePredType.hh"
#include "params/ValuePredictor.hh"
#include "sim/sim_object.hh"

namespace gem5
{

class BaseCPU;

namespace valuepred
{

/**
 * Abstract base class for load value predictors.
 *
 * The O3 CPU consults the predictor at rename, trains it at commit, and
 * notifies it of squashes so that per-thread in-flight state can be
 * discarded.
 *
 * Prediction tables are microarchitectural state and, like branch
 * predictor tables, are not checkpointed: a restored run starts cold. One
 * predictor may be handed between CPUs that run one at a time (e.g. when
 * switching CPUs), keeping its trained tables, but it must not be used by
 * two running CPUs at once. A CPU calls bindCPU() whenever it starts
 * running (at startup, or when it takes over from another CPU).
 */
class VPUnit : public SimObject
{
  public:
    using Params = ValuePredictorParams;

    VPUnit(const Params &params);

    /** Look up a prediction for the instruction described by the
     * metadata. */
    virtual VPResult valuePredict(VPPredMetaData *pred_metadata) = 0;

    /** Train the predictor with the committed result of an instruction. */
    virtual void updateValuePredictor(VPUpdateMetaData *update_metadata) = 0;

    /** Speculatively update the predictor (for back-to-back prediction). */
    virtual void
    specUpdateValuePredictor(VPSpecUpdateMetaData *spec_update_metadata) = 0;

    /**
     * Discard in-flight state of thread tid for every instruction younger
     * than seq_num.
     */
    virtual void squash(InstSeqNum seq_num, ThreadID tid) = 0;

    /** Get the value predictor type. */
    virtual ValuePredType getValuePredictorType() = 0;

    /**
     * Make cpu the running user of this predictor. Must only be called
     * when the CPU has no instructions in flight (at startup or after a
     * drain); any in-flight state left by a previous user is discarded.
     * It is a fatal error if the previous user is still running, i.e. has
     * not been switched out.
     */
    void bindCPU(const BaseCPU *cpu, unsigned cpu_num_threads);

    /** Check that no in-flight state remains after the CPU drained. */
    virtual void
    drainSanityCheck() const
    {}

  protected:
    /**
     * Discard all in-flight state of every thread. Only called when no
     * instructions are in flight.
     */
    virtual void
    resetInflightState()
    {}

    /** Number of hardware threads of the owning CPU. */
    const unsigned numThreads;

    /** The CPU that most recently started using this predictor. */
    const BaseCPU *activeCPU = nullptr;

  public:
    struct ValuePredUnitStats : public statistics::Group
    {
        ValuePredUnitStats(VPUnit *vp);

        statistics::Scalar VPcorrected;
        statistics::Scalar VPpredicted;
        statistics::Formula VPaccuracy;
        statistics::Scalar VPsupported;
        statistics::Formula VPcoverage;
    } stats;
};

} // namespace valuepred

} // namespace gem5

#endif // __CPU_VALUEPRED_VALUEPRED_UNIT_HH__
