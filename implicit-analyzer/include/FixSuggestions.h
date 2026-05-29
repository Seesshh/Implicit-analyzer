//===----------------------------------------------------------------------===//
// FixSuggestions.h
//
// Produces machine-applicable repair suggestions for each Finding.  The
// fixes are *textual* (static_cast<T>(expr)) plus a Clang FixItHint that
// covers the same range, so downstream tooling can apply them via
// clang-apply-replacements or rewriter passes.
//===----------------------------------------------------------------------===//

#ifndef IMPLICIT_ANALYZER_FIX_SUGGESTIONS_H
#define IMPLICIT_ANALYZER_FIX_SUGGESTIONS_H

#include "RiskModel.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Expr.h"
#include "clang/Basic/Diagnostic.h"

#include <string>

namespace implicit_analyzer {

class FixSuggestions {
public:
    /// Build a static_cast<>-based textual repair for \p Cast.  Returns the
    /// empty string if no useful repair can be synthesised.
    static std::string buildText(const clang::ImplicitCastExpr *Cast,
                                 clang::ASTContext &Ctx);

    /// Build a clang::FixItHint that replaces the cast's source range with
    /// the textual repair above.  Useful when the analyzer is wired into a
    /// real DiagnosticsEngine.
    static clang::FixItHint buildHint(const clang::ImplicitCastExpr *Cast,
                                      clang::ASTContext &Ctx);

    /// Tailor the human-readable message line for a given finding.
    static std::string humanMessage(const Finding &F);
};

} // namespace implicit_analyzer

#endif // IMPLICIT_ANALYZER_FIX_SUGGESTIONS_H
