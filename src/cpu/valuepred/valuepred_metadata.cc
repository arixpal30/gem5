#include "cpu/valuepred/valuepred_metadata.hh"

#include "base/logging.hh"
#include "cpu/valuepred/es_metadata.hh"

namespace gem5
{

namespace valuepred
{

std::unique_ptr<VPPredMetaData>
VPDataStructFactory::buildPredMetaData(ValuePredType type)
{
    switch (type) {
        case ValuePredType::EStride:
            return std::make_unique<ESPredMetaData>();
        case ValuePredType::IdealConstantLVP:
            return std::make_unique<VPPredMetaData>();
        default:
            panic("Unknown value predictor type %d.", static_cast<int>(type));
    }
}

std::unique_ptr<VPUpdateMetaData>
VPDataStructFactory::buildUpdateMetaData(ValuePredType type)
{
    switch (type) {
        case ValuePredType::EStride:
            return std::make_unique<ESUpdateMetaData>();
        case ValuePredType::IdealConstantLVP:
            return std::make_unique<VPUpdateMetaData>();
        default:
            panic("Unknown value predictor type %d.", static_cast<int>(type));
    }
}

std::unique_ptr<VPSpecUpdateMetaData>
VPDataStructFactory::buildSpecUpdateMetaData(ValuePredType type)
{
    switch (type) {
        case ValuePredType::EStride:
            return std::make_unique<ESSpecUpdateMetaData>();
        case ValuePredType::IdealConstantLVP:
            return std::make_unique<VPSpecUpdateMetaData>();
        default:
            panic("Unknown value predictor type %d.", static_cast<int>(type));
    }
}

} // namespace valuepred

} // namespace gem5
