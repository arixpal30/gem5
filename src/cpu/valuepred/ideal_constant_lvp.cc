#include "cpu/valuepred/ideal_constant_lvp.hh"

#include <cassert>
#include <tuple>
#include <utility>

#include "base/logging.hh"

namespace gem5
{

namespace valuepred
{

IdealConstantLVP::IdealConstantLVP(const Params &params)
    : VPUnit(params),
      satCounterBits(params.satCounterBits),
      resetConfidence(params.resetConfidence)
{}

VPResult
IdealConstantLVP::valuePredict(VPPredMetaData *pred_metadata)
{
    gem5_assert(pred_metadata, "Value predictor needs prediction metadata");

    auto it = idealConstTable.find(pred_metadata->pc);
    if (it != idealConstTable.end() && it->second.confidence.isSaturated()) {
        return {true, it->second.value};
    }
    return {false, 0};
}

void
IdealConstantLVP::updateValuePredictor(VPUpdateMetaData *update_metadata)
{
    gem5_assert(update_metadata, "Value predictor needs update metadata");

    auto it = idealConstTable.find(update_metadata->pc);
    if (it == idealConstTable.end()) {
        // Not found, allocate a new entry.
        [[maybe_unused]] auto [new_it, success] = idealConstTable.emplace(
            std::piecewise_construct,
            std::forward_as_tuple(update_metadata->pc),
            std::forward_as_tuple(satCounterBits,
                                  update_metadata->actualValue));
        assert(success);
    } else {
        // Found: train the confidence counter on the committed value.
        bool valid_actual_value =
            update_metadata->actualValue != 0xdeadbeefULL;
        if (valid_actual_value &&
            update_metadata->actualValue == it->second.value) {
            it->second.confidence++;
        } else {
            if (resetConfidence) {
                it->second.confidence.reset();
            } else {
                it->second.confidence--;
            }
            it->second.value = update_metadata->actualValue;
        }
    }
}

void
IdealConstantLVP::specUpdateValuePredictor(
    VPSpecUpdateMetaData *spec_update_metadata)
{
    // Do nothing
}

void
IdealConstantLVP::squash(InstSeqNum seq_num, ThreadID tid)
{
    // No in-flight state to discard.
}

} // namespace valuepred

} // namespace gem5
