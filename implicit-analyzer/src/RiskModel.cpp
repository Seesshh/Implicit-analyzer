//===----------------------------------------------------------------------===//
// RiskModel.cpp
//===----------------------------------------------------------------------===//

#include "RiskModel.h"

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// Per-axis weights.  These match the project specification.
//===----------------------------------------------------------------------===//
int RiskModel::scoreFor(ConversionKind k) const {
    switch (k) {
        case ConversionKind::FloatToInt:     return 8;
        case ConversionKind::SignedUnsigned: return 7;
        case ConversionKind::NarrowingInt:   return 6;
        case ConversionKind::EnumToInt:      return 5;
        case ConversionKind::PrecisionLoss:  return 4;
        case ConversionKind::IntToBool:      return 3;
        case ConversionKind::Widening:       return 1;
        case ConversionKind::Other:          return 0;
    }
    return 0;
}

int RiskModel::scoreFor(ConversionContext c) const {
    switch (c) {
        case ConversionContext::ArrayIndex:       return 10;
        case ConversionContext::LoopBound:        return  9;
        case ConversionContext::MemoryAllocation: return  9;
        case ConversionContext::Comparison:       return  8;
        case ConversionContext::BranchCondition:  return  7;
        case ConversionContext::SwitchCondition:  return  7;
        case ConversionContext::ApiBoundary:      return  6;
        case ConversionContext::Initialization:   return  5;
        case ConversionContext::Arithmetic:       return  4;
        case ConversionContext::Unknown:          return  2;
        case ConversionContext::Logging:          return  1;
    }
    return 0;
}

int RiskModel::totalScore(ConversionKind k, ConversionContext c) const {
    return scoreFor(k) + scoreFor(c);
}

RiskLevel RiskModel::levelFor(int totalScore) const {
    if (totalScore >= highThreshold_)   return RiskLevel::High;
    if (totalScore >= mediumThreshold_) return RiskLevel::Medium;
    return RiskLevel::Low;
}

//===----------------------------------------------------------------------===//
// Stringification helpers.  Kept separate so they can be reused by the
// terminal and JSON reporters without duplication.
//===----------------------------------------------------------------------===//
std::string RiskModel::toString(ConversionKind k) {
    switch (k) {
        case ConversionKind::FloatToInt:     return "float-to-int";
        case ConversionKind::SignedUnsigned: return "signed-unsigned";
        case ConversionKind::NarrowingInt:   return "narrowing-int";
        case ConversionKind::EnumToInt:      return "enum-to-int";
        case ConversionKind::PrecisionLoss:  return "precision-loss";
        case ConversionKind::IntToBool:      return "int-to-bool";
        case ConversionKind::Widening:       return "widening";
        case ConversionKind::Other:          return "other";
    }
    return "unknown";
}

std::string RiskModel::toString(ConversionContext c) {
    switch (c) {
        case ConversionContext::ArrayIndex:       return "array-index";
        case ConversionContext::LoopBound:        return "loop-bound";
        case ConversionContext::Comparison:       return "comparison";
        case ConversionContext::BranchCondition:  return "branch-condition";
        case ConversionContext::SwitchCondition:  return "switch-condition";
        case ConversionContext::ApiBoundary:      return "api-boundary";
        case ConversionContext::Initialization:   return "initialization";
        case ConversionContext::Arithmetic:       return "arithmetic";
        case ConversionContext::MemoryAllocation: return "memory-allocation";
        case ConversionContext::Logging:          return "logging";
        case ConversionContext::Unknown:          return "unknown";
    }
    return "unknown";
}

std::string RiskModel::toString(RiskLevel l) {
    switch (l) {
        case RiskLevel::Low:    return "LOW";
        case RiskLevel::Medium: return "MEDIUM";
        case RiskLevel::High:   return "HIGH";
    }
    return "UNKNOWN";
}

} // namespace implicit_analyzer
