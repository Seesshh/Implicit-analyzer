//===----------------------------------------------------------------------===//
// Diagnostics.h
//
// Pretty-prints a vector<Finding> to a std::ostream in a compiler-style
// format with ANSI colour where appropriate.
//
// We deliberately do *not* use clang::DiagnosticsEngine for the terminal
// output: the engine has its own threshold-based suppression and we want
// total control of the formatting.  We still produce FixItHints elsewhere
// (see FixSuggestions) for tooling integration.
//===----------------------------------------------------------------------===//

#ifndef IMPLICIT_ANALYZER_DIAGNOSTICS_H
#define IMPLICIT_ANALYZER_DIAGNOSTICS_H

#include "RiskModel.h"
#include <ostream>
#include <vector>

namespace implicit_analyzer {

class Diagnostics {
public:
    /// Print every medium/high finding to \p OS.  Returns the number of
    /// findings actually emitted (i.e. those that survive filtering).
    static size_t print(const std::vector<Finding> &Findings,
                        std::ostream &OS,
                        bool useColor = true);

    /// Print a short summary line: total findings, breakdown by level.
    static void printSummary(const std::vector<Finding> &Findings,
                             std::ostream &OS,
                             bool useColor = true);
};

} // namespace implicit_analyzer

#endif // IMPLICIT_ANALYZER_DIAGNOSTICS_H
