//===----------------------------------------------------------------------===//
// Diagnostics.cpp
//===----------------------------------------------------------------------===//

#include "Diagnostics.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// ANSI colour helpers.  We only use them when stdout is a tty and the
// caller asked for colour.
//===----------------------------------------------------------------------===//
namespace {

constexpr const char *kReset  = "\033[0m";
constexpr const char *kBold   = "\033[1m";
constexpr const char *kRed    = "\033[31m";
constexpr const char *kYellow = "\033[33m";
constexpr const char *kCyan   = "\033[36m";
constexpr const char *kGreen  = "\033[32m";
constexpr const char *kGrey   = "\033[90m";

const char *colorFor(RiskLevel level) {
    switch (level) {
        case RiskLevel::High:   return kRed;
        case RiskLevel::Medium: return kYellow;
        case RiskLevel::Low:    return kGreen;
    }
    return kReset;
}

std::string maybe(const char *code, bool on) {
    return on ? std::string(code) : std::string();
}

} // namespace

//===----------------------------------------------------------------------===//
// print -- the main per-finding renderer.
//===----------------------------------------------------------------------===//
size_t Diagnostics::print(const std::vector<Finding> &Findings,
                          std::ostream &OS,
                          bool useColor) {
    // Sort: highest risk first, then by file/line for stability.
    auto sorted = Findings;
    std::sort(sorted.begin(), sorted.end(),
              [](const Finding &a, const Finding &b) {
                  if (a.riskScore != b.riskScore) return a.riskScore > b.riskScore;
                  if (a.file     != b.file)      return a.file     <  b.file;
                  return a.line < b.line;
              });

    size_t printed = 0;
    for (const auto &F : sorted) {
        if (F.riskLevel == RiskLevel::Low) continue;

        const char *clr = colorFor(F.riskLevel);

        OS << maybe(kBold, useColor)
           << "[" << RiskModel::toString(F.riskLevel) << " RISK] "
           << maybe(kReset, useColor)
           << maybe(clr, useColor)
           << F.file << ":" << F.line << ":" << F.column
           << maybe(kReset, useColor)
           << "\n";

        OS << "  " << maybe(kCyan, useColor) << "conversion: "
           << maybe(kReset, useColor)
           << RiskModel::toString(F.kind)
           << "  (" << F.fromType << " -> " << F.toType << ")"
           << "\n";

        OS << "  " << maybe(kCyan, useColor) << "context:    "
           << maybe(kReset, useColor)
           << RiskModel::toString(F.context)
           << "\n";

        OS << "  " << maybe(kCyan, useColor) << "score:      "
           << maybe(kReset, useColor)
           << F.riskScore
           << "  (conversion=" << F.conversionScore
           << ", context="    << F.contextScore << ")"
           << "\n";

        if (!F.humanMessage.empty()) {
            OS << "  " << maybe(kCyan, useColor) << "message:    "
               << maybe(kReset, useColor) << F.humanMessage << "\n";
        }

        if (!F.snippet.empty()) {
            OS << "  " << maybe(kGrey, useColor) << "snippet:    "
               << maybe(kReset, useColor) << F.snippet << "\n";
        }

        if (!F.fixSuggestion.empty()) {
            OS << "  " << maybe(kGreen, useColor) << "fix:        "
               << maybe(kReset, useColor) << F.fixSuggestion << "\n";
        }

        OS << "\n";
        ++printed;
    }
    return printed;
}

//===----------------------------------------------------------------------===//
// printSummary -- short headline counts.
//===----------------------------------------------------------------------===//
void Diagnostics::printSummary(const std::vector<Finding> &Findings,
                               std::ostream &OS,
                               bool useColor) {
    size_t high = 0, med = 0;
    for (const auto &F : Findings) {
        if (F.riskLevel == RiskLevel::High)   ++high;
        if (F.riskLevel == RiskLevel::Medium) ++med;
    }

    OS << maybe(kBold, useColor)
       << "==================== Analysis Summary ====================\n"
       << maybe(kReset, useColor)
       << "  " << maybe(kRed,    useColor) << "HIGH:   " << high
       << maybe(kReset, useColor) << "\n"
       << "  " << maybe(kYellow, useColor) << "MEDIUM: " << med
       << maybe(kReset, useColor) << "\n"
       << "  Total reported: " << (high + med) << "\n"
       << maybe(kBold, useColor)
       << "==========================================================\n"
       << maybe(kReset, useColor);
}

} // namespace implicit_analyzer
