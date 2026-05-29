//===----------------------------------------------------------------------===//
// JsonReporter.h
//
// Serialises a vector<Finding> to JSON.  We hand-roll the JSON to avoid an
// external dependency; the schema is small and stable.
//
// Example output for a single finding:
//
//   {
//     "file": "test.cpp",
//     "line": 14,
//     "column": 23,
//     "conversion": "float-to-int",
//     "from_type": "double",
//     "to_type": "int",
//     "context": "loop-bound",
//     "risk_score": 17,
//     "risk_level": "HIGH",
//     "fix": "static_cast<int>(x)",
//     "message": "..."
//   }
//===----------------------------------------------------------------------===//

#ifndef IMPLICIT_ANALYZER_JSON_REPORTER_H
#define IMPLICIT_ANALYZER_JSON_REPORTER_H

#include "RiskModel.h"
#include <string>
#include <vector>

namespace implicit_analyzer {

class JsonReporter {
public:
    /// Serialise to a string.
    static std::string toJson(const std::vector<Finding> &Findings);

    /// Write the JSON report to a file on disk.  Returns false on I/O error.
    static bool writeFile(const std::vector<Finding> &Findings,
                          const std::string &Path);

private:
    /// Escape a string for embedding in JSON.
    static std::string escape(const std::string &In);
};

} // namespace implicit_analyzer

#endif // IMPLICIT_ANALYZER_JSON_REPORTER_H
