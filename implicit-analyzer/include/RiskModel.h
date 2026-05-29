//===----------------------------------------------------------------------===//
// RiskModel.h
//
// Data structures and constants used by the risk-scoring engine.
//
// The risk model is intentionally simple: every implicit conversion finding
// is the sum of a *conversion severity* and a *context severity*.  This lets
// us tune the model independently along each axis without rewriting the
// analysis logic.
//===----------------------------------------------------------------------===//

#ifndef IMPLICIT_ANALYZER_RISK_MODEL_H
#define IMPLICIT_ANALYZER_RISK_MODEL_H

#include <string>

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// Conversion categories
//
// We classify each implicit cast we see into one of these buckets.  The bucket
// determines the *conversion severity* component of the total risk score.
//===----------------------------------------------------------------------===//
enum class ConversionKind {
    FloatToInt,          // weight: 8 - precision and range loss
    SignedUnsigned,      // weight: 7 - sign reinterpretation bugs
    NarrowingInt,        // weight: 6 - high-order bits truncated
    EnumToInt,           // weight: 5 - loss of type intent
    IntToBool,           // weight: 3 - nonzero collapses to true
    PrecisionLoss,       // weight: 4 - e.g. double->float
    Widening,            // weight: 1 - generally safe
    Other,               // weight: 0 - uninteresting / structural
};

//===----------------------------------------------------------------------===//
// Context categories
//
// Where in the program the conversion happens.  An identical conversion can
// be harmless in a log statement and catastrophic as an array index.
//===----------------------------------------------------------------------===//
enum class ConversionContext {
    ArrayIndex,          // weight: 10 - OOB if it wraps or truncates
    LoopBound,           // weight:  9 - infinite loops, OOB
    MemoryAllocation,    // weight:  9 - size_t and friends
    Comparison,          // weight:  8 - sign-compare bugs (spec: comparisons)
    BranchCondition,     // weight:  7 - control-flow corruption
    SwitchCondition,     // weight:  7 - enum-to-int in switch (spec)
    ApiBoundary,         // weight:  6 - call/return between modules
    Initialization,      // weight:  5 - variable initializer / declaration
    Arithmetic,          // weight:  4 - subtle overflow
    Logging,             // weight:  1 - cosmetic
    Unknown,             // weight:  2 - default catch-all
};

//===----------------------------------------------------------------------===//
// Severity buckets reported to the user.
//===----------------------------------------------------------------------===//
enum class RiskLevel {
    Low,      // 0..5  - suppressed
    Medium,   // 6..12 - reported
    High,     // 13+   - reported with emphasis
};

//===----------------------------------------------------------------------===//
// A single analysis finding.  This is the canonical structure that flows
// through the diagnostics, JSON, and fix-it backends.
//===----------------------------------------------------------------------===//
struct Finding {
    std::string         file;
    unsigned            line          = 0;
    unsigned            column        = 0;
    unsigned            endLine       = 0;     // end of the cast's source range
    unsigned            endColumn     = 0;
    std::string         fromType;
    std::string         toType;
    ConversionKind      kind          = ConversionKind::Other;
    ConversionContext   context       = ConversionContext::Unknown;
    int                 conversionScore = 0;
    int                 contextScore    = 0;
    int                 riskScore       = 0;
    RiskLevel           riskLevel       = RiskLevel::Low;
    std::string         snippet;        // original source text, if recoverable
    std::string         fixSuggestion;  // e.g. "static_cast<int>(x)"
    std::string         humanMessage;   // short human-readable description

    // ---- Rich AST metadata (exposed in JSON + frontend) ----------------
    std::string         castKind;       // Clang CastKind spelling, e.g. "FloatingToIntegral"
    std::string         parentNode;     // immediate AST parent class name
    std::string         enclosingFunction; // name of the function it lives in
    std::string         parentChain;    // "ForStmt > BinaryOperator > ImplicitCastExpr"
    unsigned            fromWidthBits = 0;  // bit width of source type
    unsigned            toWidthBits   = 0;  // bit width of dest type
    bool                fromSigned    = false;
    bool                toSigned      = false;
    bool                inMacro       = false;  // expansion came from a macro
};

//===----------------------------------------------------------------------===//
// The RiskModel turns a (ConversionKind, ConversionContext) pair into a
// numeric score and a RiskLevel bucket.
//===----------------------------------------------------------------------===//
class RiskModel {
public:
    // Default thresholds match the project spec but are configurable.
    RiskModel(int mediumThreshold = 6, int highThreshold = 13)
        : mediumThreshold_(mediumThreshold), highThreshold_(highThreshold) {}

    int  scoreFor(ConversionKind k) const;
    int  scoreFor(ConversionContext c) const;
    int  totalScore(ConversionKind k, ConversionContext c) const;
    RiskLevel levelFor(int totalScore) const;

    // Stringification helpers used by the JSON and terminal reporters.
    static std::string toString(ConversionKind k);
    static std::string toString(ConversionContext c);
    static std::string toString(RiskLevel l);

private:
    int mediumThreshold_;
    int highThreshold_;
};

} // namespace implicit_analyzer

#endif // IMPLICIT_ANALYZER_RISK_MODEL_H
