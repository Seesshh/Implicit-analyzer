//===----------------------------------------------------------------------===//
// main.cpp
//
// Driver for the Implicit Conversion Hazard Analyzer.  Uses LibTooling's
// CommonOptionsParser to handle compilation databases and -- separated
// compile-command arguments transparently.
//
// Usage:
//
//   implicit-analyzer file.cpp [more.cpp...] -- [compile flags]
//
// or, if a compile_commands.json is present in the build tree:
//
//   implicit-analyzer -p build/ file.cpp
//
// Options:
//
//   --json-out=<path>      write the JSON report to <path> (default:
//                          output/report.json)
//   --no-color             disable ANSI colour in the terminal report
//   --medium-threshold=N   override the score threshold for MEDIUM
//   --high-threshold=N     override the score threshold for HIGH
//===----------------------------------------------------------------------===//

#include "ConversionVisitor.h"
#include "Diagnostics.h"
#include "JsonReporter.h"
#include "RiskModel.h"

#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/CommandLine.h"

#include <iostream>
#include <string>

using namespace clang::tooling;
using namespace llvm;
using namespace implicit_analyzer;

//===----------------------------------------------------------------------===//
// Command-line options.
//===----------------------------------------------------------------------===//
static cl::OptionCategory ToolCategory("implicit-analyzer options");

static cl::opt<std::string> JsonOut(
    "json-out",
    cl::desc("Path to write JSON report (default: output/report.json)"),
    cl::value_desc("path"),
    cl::init("output/report.json"),
    cl::cat(ToolCategory));

static cl::opt<bool> NoColor(
    "no-color",
    cl::desc("Disable ANSI colour codes in terminal output"),
    cl::init(false),
    cl::cat(ToolCategory));

static cl::opt<int> MediumThreshold(
    "medium-threshold",
    cl::desc("Score threshold for MEDIUM findings (default: 6)"),
    cl::init(6),
    cl::cat(ToolCategory));

static cl::opt<int> HighThreshold(
    "high-threshold",
    cl::desc("Score threshold for HIGH findings (default: 13)"),
    cl::init(13),
    cl::cat(ToolCategory));

static cl::opt<bool> Quiet(
    "quiet",
    cl::desc("Suppress per-finding terminal output (still writes JSON)"),
    cl::init(false),
    cl::cat(ToolCategory));

//===----------------------------------------------------------------------===//
// main
//===----------------------------------------------------------------------===//
int main(int argc, const char **argv) {
    // CommonOptionsParser does almost all the heavy lifting for libTooling
    // command-line apps: it understands compilation databases, the -- magic
    // separator, and integrates with llvm::cl.
    auto ExpectedParser =
        CommonOptionsParser::create(argc, argv, ToolCategory);
    if (!ExpectedParser) {
        llvm::errs() << toString(ExpectedParser.takeError());
        return 1;
    }
    CommonOptionsParser &OptionsParser = ExpectedParser.get();

    ClangTool Tool(OptionsParser.getCompilations(),
                   OptionsParser.getSourcePathList());

    // Set up the risk model with any user-overridden thresholds.
    RiskModel Risk(MediumThreshold, HighThreshold);

    // Shared findings buffer that the factory fills as ClangTool runs.
    std::vector<Finding> Findings;
    ConversionActionFactory Factory(Risk, Findings);

    int rc = Tool.run(&Factory);
    if (rc != 0) {
        std::cerr << "warning: clang reported issues while parsing one or "
                     "more input files (exit code " << rc << ")\n";
        // We continue to emit findings for files that did parse successfully.
    }

    // ---- Terminal report. ---------------------------------------------
    bool useColor = !NoColor;
    if (!Quiet) {
        Diagnostics::print(Findings, std::cout, useColor);
        Diagnostics::printSummary(Findings, std::cout, useColor);
    }

    // ---- JSON report. -------------------------------------------------
    if (!JsonOut.empty()) {
        if (!JsonReporter::writeFile(Findings, JsonOut)) {
            std::cerr << "error: failed to write JSON report to "
                      << JsonOut << "\n";
            return 2;
        }
        if (!Quiet) {
            std::cout << "JSON report written to: " << JsonOut << "\n";
        }
    }

    // Return a non-zero exit code if we found HIGH issues -- handy for CI.
    for (const auto &F : Findings) {
        if (F.riskLevel == RiskLevel::High) return 10;
    }
    return 0;
}
