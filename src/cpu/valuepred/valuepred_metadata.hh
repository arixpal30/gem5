#ifndef __CPU_VALUEPRED_VALUEPRED_METADATA_HH__
#define __CPU_VALUEPRED_VALUEPRED_METADATA_HH__

#include <memory>

#include "base/types.hh"
#include "cpu/inst_seq.hh"
#include "enums/ValuePredType.hh"

namespace gem5
{

namespace valuepred
{

/** Information handed to a value predictor when a prediction is made. */
class VPPredMetaData
{
  public:
    Addr pc = 0;
    InstSeqNum seqNum = 0;
    ThreadID tid = 0;

    virtual ~VPPredMetaData() = default;
};

/** Information handed to a value predictor when an instruction commits. */
class VPUpdateMetaData
{
  public:
    Addr pc = 0;
    InstSeqNum seqNum = 0;
    ThreadID tid = 0;
    RegVal actualValue = 0;
    bool isMisprediction = false;

    virtual ~VPUpdateMetaData() = default;
};

/** Information for speculative predictor updates (currently unused). */
class VPSpecUpdateMetaData
{
  public:
    virtual ~VPSpecUpdateMetaData() = default;
};

/** The outcome of a value prediction lookup. */
struct VPResult
{
    /** True if the predicted value should be used speculatively. */
    bool speculative = false;
    /** The predicted value. */
    RegVal value = 0;
};

/**
 * Builds the predictor-specific metadata structure for the given value
 * predictor type.
 */
class VPDataStructFactory
{
  public:
    static std::unique_ptr<VPPredMetaData>
    buildPredMetaData(ValuePredType type);

    static std::unique_ptr<VPUpdateMetaData>
    buildUpdateMetaData(ValuePredType type);

    static std::unique_ptr<VPSpecUpdateMetaData>
    buildSpecUpdateMetaData(ValuePredType type);
};

} // namespace valuepred

} // namespace gem5

#endif // __CPU_VALUEPRED_VALUEPRED_METADATA_HH__
