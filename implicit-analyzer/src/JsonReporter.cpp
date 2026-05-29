//===----------------------------------------------------------------------===//
// JsonReporter.cpp
//
// Hand-rolled JSON serialiser.  Pulling in nlohmann/json would be easier but
// is overkill for our small fixed schema; we'd rather keep the build simple.
//===----------------------------------------------------------------------===//

#include "JsonReporter.h"

#include <fstream>
#include <sstream>

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// escape -- minimal JSON string escaping.  Handles the characters required
// by RFC 8259.
//===----------------------------------------------------------------------===//
std::string JsonReporter::escape(const std::string &In) {
    std::string Out;
    Out.reserve(In.size() + 8);
    for (char c : In) {
        switch (c) {
            case '"':  Out += "\\\""; break;
            case '\\': Out += "\\\\"; break;
            case '\b': Out += "\\b";  break;
            case '\f': Out += "\\f";  break;
            case '\n': Out += "\\n";  break;
            case '\r': Out += "\\r";  break;
            case '\t': Out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    Out += buf;
                } else {
                    Out += c;
                }
        }
    }
    return Out;
}

//===----------------------------------------------------------------------===//
// toJson -- emit a JSON document of the form:
//
// {
//   "findings": [ {...}, {...}, ... ],
//   "summary":  { "high": N, "medium": M, "total": N+M }
// }
//===----------------------------------------------------------------------===//
std::string JsonReporter::toJson(const std::vector<Finding> &Findings) {
    std::ostringstream OS;
    OS << "{\n  \"findings\": [\n";

    size_t high = 0, med = 0;
    bool first = true;
    for (const auto &F : Findings) {
        if (F.riskLevel == RiskLevel::Low) continue;
        if (F.riskLevel == RiskLevel::High)   ++high;
        if (F.riskLevel == RiskLevel::Medium) ++med;

        if (!first) OS << ",\n";
        first = false;

        OS << "    {\n"
           << "      \"file\": \""        << escape(F.file)        << "\",\n"
           << "      \"line\": "          << F.line                << ",\n"
           << "      \"column\": "        << F.column              << ",\n"
           << "      \"end_line\": "      << F.endLine             << ",\n"
           << "      \"end_column\": "    << F.endColumn           << ",\n"
           << "      \"conversion\": \""  << escape(RiskModel::toString(F.kind))   << "\",\n"
           << "      \"from_type\": \""   << escape(F.fromType)    << "\",\n"
           << "      \"to_type\": \""     << escape(F.toType)      << "\",\n"
           << "      \"context\": \""     << escape(RiskModel::toString(F.context)) << "\",\n"
           << "      \"conversion_score\": " << F.conversionScore << ",\n"
           << "      \"context_score\": "    << F.contextScore    << ",\n"
           << "      \"risk_score\": "       << F.riskScore       << ",\n"
           << "      \"risk_level\": \""  << escape(RiskModel::toString(F.riskLevel)) << "\",\n"
           << "      \"snippet\": \""     << escape(F.snippet)    << "\",\n"
           << "      \"fix\": \""         << escape(F.fixSuggestion) << "\",\n"
           << "      \"message\": \""     << escape(F.humanMessage)  << "\",\n"
           << "      \"metadata\": {\n"
           << "        \"cast_kind\": \""      << escape(F.castKind)          << "\",\n"
           << "        \"parent_node\": \""    << escape(F.parentNode)        << "\",\n"
           << "        \"parent_chain\": \""   << escape(F.parentChain)       << "\",\n"
           << "        \"enclosing_function\": \"" << escape(F.enclosingFunction) << "\",\n"
           << "        \"from_width_bits\": "  << F.fromWidthBits             << ",\n"
           << "        \"to_width_bits\": "    << F.toWidthBits               << ",\n"
           << "        \"from_signed\": "      << (F.fromSigned ? "true" : "false") << ",\n"
           << "        \"to_signed\": "        << (F.toSigned ? "true" : "false")   << ",\n"
           << "        \"in_macro\": "         << (F.inMacro ? "true" : "false")    << "\n"
           << "      }\n"
           << "    }";
    }
    OS << "\n  ],\n";
    OS << "  \"summary\": {\n"
       << "    \"high\": "   << high << ",\n"
       << "    \"medium\": " << med  << ",\n"
       << "    \"total\": "  << (high + med) << "\n"
       << "  }\n"
       << "}\n";
    return OS.str();
}

//===----------------------------------------------------------------------===//
// writeFile -- convenience wrapper.
//===----------------------------------------------------------------------===//
bool JsonReporter::writeFile(const std::vector<Finding> &Findings,
                             const std::string &Path) {
    std::ofstream Out(Path);
    if (!Out.is_open()) return false;
    Out << toJson(Findings);
    return static_cast<bool>(Out);
}

} // namespace implicit_analyzer
