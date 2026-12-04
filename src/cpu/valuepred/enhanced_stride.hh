/*
 * EStride is largely based on the open-source implementation of the
 * 1st-place Championship Value Prediction (CVP-1) submission.
 *
 * The version in this codebase is adapted and modified for our environment
 * by Yibo Zhang <yb_zhang@mail.ustc.edu.cn>; it is not intended to be a
 * bit-exact copy of the original code.
 *
 * For detailed background and reference material:
 * Paper: https://microarch.org/cvp1/papers/Seznec.pdf
 * Open-source implementation:
 *     https://www.microarch.org/cvp1/code/Seznec.tar.gz
 * Official website: https://www.microarch.org/cvp1/
 */

#ifndef __CPU_VALUEPRED_ENHANCED_STRIDE_HH__
#define __CPU_VALUEPRED_ENHANCED_STRIDE_HH__

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "base/named.hh"
#include "base/random.hh"
#include "base/statistics.hh"
#include "base/types.hh"
#include "cpu/valuepred/es_metadata.hh"
#include "cpu/valuepred/valuepred_unit.hh"
#include "params/EStride.hh"

namespace gem5
{

namespace valuepred
{

class EStride : public VPUnit
{
  private:
    using Params = EStrideParams;
    using UpdateConfDecision = std::pair<bool, int>;

    // some instruction latency, these are pre-existing data.
    // todo: This data needs to be updated to the real observed data
    // in the simulator and used when the ES is updated.
    static constexpr uint64_t FASTINSTTIME = 100u;
    static constexpr uint64_t L1HITMAXTIME = 100u;
    static constexpr uint64_t L2HITMAXTIME = 100u;
    static constexpr uint64_t L3HITMAXTIME = 100u;

    class ESEntry
    {
      public:
        uint32_t tag = 0;
        int confidence = 0;
        // todo: we can also control the bits of stride
        int64_t stride = 0;
        RegVal lastValue = 0;
        // now only use 2 bits useful
        // todo: we can also control the bits of useful
        int useful = 0;
        unsigned notFirstAppear = 0;
    };

    // The core of the separately wrapped inflight instruction window is just
    // a map. **Note that the number of instructions in inflight is not the
    // same as the number of instructions with the same pc in the ROB, and
    // many instructions inflighted at the front of the pipeline have not yet
    // entered the ROB.** One window is kept per hardware thread.
    class InflightWindow : public Named
    {
      public:
        int windowTagLength;
        bool idealWindow;
        std::unordered_map<uint64_t, int> windows;

        // just a count for debug
        int windowActiveCount;

        InstSeqNum lastSeqNum;

        InflightWindow(const std::string &name, int window_tag_length,
                       bool ideal_window);

        // Returns the number of inflights and updates
        // the inflight window.
        int addToInflightWindow(Addr pc);

        // remove from window in commit stage
        void removeFromWindow(Addr pc, InstSeqNum seq_num);

        // clear in squash
        void squash(InstSeqNum seq_num);

        /** Forget all state, including the last squash boundary. */
        void reset();

        /** Whether no instruction is recorded as in flight. */
        bool
        empty() const
        {
            return windows.empty() && windowActiveCount == 0;
        }

      private:
        // now not support hashMethod for inflight window
        using HashMethod = uint64_t (*)(uint64_t, int);
        HashMethod hashMethod;
    };

    const int ways;
    const int strideWidth;
    const int tagWidth;
    const int logESTBEntrys;
    const int entryCounts;
    const int logMaxConfidence;
    const int maxConfidence;
    const int confidenceThreshold;
    const bool enableTimeMsgInUpdate;

    /** Per-thread in-flight windows. */
    std::vector<InflightWindow> inflightWindows;

    std::vector<std::vector<ESEntry>> esTables;

    Random::RandomPtr rng = Random::genRandom();

    // This function really implements the prediction function.
    VPResult doPredict(ESPredMetaData *es_pred_metadata, int inflights);

    // extend strideWidth-bits stride to a 64-bit stride for calculation
    int64_t extendStride(int64_t entry_stride) const;

    // Pass in pc and the nth way, and hash to get the index of the nth way.
    uint32_t pcHashToWayIndex(Addr pc, int way) const;
    // Pass in pc and the nth way, and hash to get the tag of the nth way.
    uint32_t pcHashToTag(Addr pc, int way) const;

    // return not-zero value if not equals
    uint32_t compareTags(uint32_t tag1, uint32_t tag2) const;

    // Returns a decision about whether to update the entry.
    UpdateConfDecision
    decideToUpdate(const ESUpdateMetaData *es_update_metadata, int64_t stride);

    // in update time, when we can't allocate new entry, try dec useful count
    uint32_t tryDecUseful(const ESEntry &entry);

  public:
    EStride(const Params &params);

    VPResult valuePredict(VPPredMetaData *pred_metadata) override;

    void updateValuePredictor(VPUpdateMetaData *update_metadata) override;

    // In reality, the value prediction at the beginning of the fetch phase
    // needs to be updated speculatively to ensure that the number of
    // inflight instructions is updated in time for the back-to-back
    // execution. However, the simulator's value prediction works in the
    // rename phase, where all instructions are about to enter or have
    // already entered the ROB, and speculative updates may no longer be
    // needed.
    void specUpdateValuePredictor(
        VPSpecUpdateMetaData *spec_update_metadata) override;

    void squash(InstSeqNum seq_num, ThreadID tid) override;

    void drainSanityCheck() const override;

    ValuePredType
    getValuePredictorType() override
    {
        return ValuePredType::EStride;
    }

  protected:
    void resetInflightState() override;

  private:
    // for dump some data
    std::unordered_map<Addr, std::pair<int32_t, std::string>>
        fluentInstructions;

  public:
    struct EStrideStats : public statistics::Group
    {
        statistics::Vector2d allocate;
        statistics::Vector2d strideNotEquals;
        statistics::Vector2d strideEquals;

        // Records the number of inflight instructions with the
        // same hash value in the inflight window when the
        // inflight window is accessed for value prediction.
        statistics::SparseHistogram inflightSH;

        EStrideStats(statistics::Group *parent);
    } esstats;
};

} // namespace valuepred

} // namespace gem5

#endif // __CPU_VALUEPRED_ENHANCED_STRIDE_HH__
