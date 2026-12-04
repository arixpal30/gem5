#ifndef __CPU_VALUEPRED_ES_METADATA_HH__
#define __CPU_VALUEPRED_ES_METADATA_HH__

#include <cstdint>
#include <string_view>

#include "cpu/valuepred/valuepred_metadata.hh"

namespace gem5
{

namespace valuepred
{

class ESPredMetaData : public VPPredMetaData
{
};

class ESUpdateMetaData : public VPUpdateMetaData
{
  public:
    bool isLoadInst = false;
    uint64_t inflightTime = 0;
    // for debug
    std::string_view disas;
};

class ESSpecUpdateMetaData : public VPSpecUpdateMetaData
{
};

} // namespace valuepred

} // namespace gem5

#endif // __CPU_VALUEPRED_ES_METADATA_HH__
