//===----------------------------------------------------------------------===//
// ContextAnalyzer.h
//
// Given an ImplicitCastExpr node, walks up the AST using the parent map
// exposed by ASTContext to determine what kind of program construct the
// conversion appears in.  This drives the context-severity portion of the
// risk score.
//
// Why parent traversal?  Clang's AST is built top-down, so a node does not
// directly know its parent.  ASTContext::getParents() returns the dynamic
// parent(s) of a node, which is exactly what we need to ask "is this cast
// inside an array subscript?", etc.
//===----------------------------------------------------------------------===//

#ifndef IMPLICIT_ANALYZER_CONTEXT_ANALYZER_H
#define IMPLICIT_ANALYZER_CONTEXT_ANALYZER_H

#include "RiskModel.h"
#include "clang/AST/ASTContext.h"
#include "clang/AST/Expr.h"

namespace implicit_analyzer {

class ContextAnalyzer {
public:
    explicit ContextAnalyzer(clang::ASTContext &Ctx) : Ctx_(Ctx) {}

    /// Walk parents of \p Cast to determine the syntactic context in which
    /// it appears.  Returns Unknown if no informative ancestor is found
    /// within a small bounded number of steps.
    ConversionContext classify(const clang::Expr *Cast) const;

    /// Build a "Parent > Parent > ImplicitCastExpr" chain string for the
    /// node, useful as metadata in the report and frontend.
    std::string parentChain(const clang::Expr *Cast) const;

    /// Name of the immediate AST parent's class (e.g. "ForStmt").
    std::string immediateParent(const clang::Expr *Cast) const;

    /// Name of the function the cast appears inside, or "" if global.
    std::string enclosingFunction(const clang::Expr *Cast) const;

private:
    clang::ASTContext &Ctx_;

    /// Maximum number of parent steps we will follow before giving up.
    /// In practice 6 is plenty: an ImplicitCastExpr is usually one or two
    /// hops away from the meaningful enclosing statement.
    static constexpr int kMaxDepth = 8;
};

} // namespace implicit_analyzer

#endif // IMPLICIT_ANALYZER_CONTEXT_ANALYZER_H
