#ifndef __CPU_VALUEPRED_IDEAL_CONSTANT_LVP_HH__
#define __CPU_VALUEPRED_IDEAL_CONSTANT_LVP_HH__

#include <unordered_map>

#include "base/sat_counter.hh"
#include "base/types.hh"
#include "cpu/valuepred/valuepred_unit.hh"
#include "params/IdealConstantLVP.hh"

namespace gem5
{

namespace valuepred
{

/**
 * Ideal (unbounded) constant load value predictor, used to explore the upper
 * bound and parameter space of constant value prediction.
 */
class IdealConstantLVP : public VPUnit
{
  private:
    using Params = IdealConstantLVPParams;

    struct ICEntry
    {
        SatCounter16 confidence;
        RegVal value;

        ICEntry(unsigned sat_counter_bits, RegVal v)
            : confidence(sat_counter_bits, 0), value(v)
        {}
    };

    std::unordered_map<Addr, ICEntry> idealConstTable;

    const unsigned satCounterBits;
    const bool resetConfidence;

  public:
    IdealConstantLVP(const Params &params);

    VPResult valuePredict(VPPredMetaData *pred_metadata) override;

    void updateValuePredictor(VPUpdateMetaData *update_metadata) override;

    void specUpdateValuePredictor(
        VPSpecUpdateMetaData *spec_update_metadata) override;

    void squash(InstSeqNum seq_num, ThreadID tid) override;

    ValuePredType
    getValuePredictorType() override
    {
        return ValuePredType::IdealConstantLVP;
    }
};

} // namespace valuepred

} // namespace gem5

#endif // __CPU_VALUEPRED_IDEAL_CONSTANT_LVP_HH__
