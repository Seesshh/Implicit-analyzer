//===----------------------------------------------------------------------===//
// ConversionVisitor.h
//
// The heart of the analyzer.  ConversionVisitor is a RecursiveASTVisitor that
// fires on every ImplicitCastExpr in the translation unit.  For each cast it:
//
//   1. Decides whether the cast is interesting (skipping trivial,
//      compiler-synthesized casts like LValueToRValue).
//   2. Categorises the cast into one of the ConversionKind buckets.
//   3. Asks the ContextAnalyzer to classify its surrounding context.
//   4. Asks the RiskModel for a score and level.
//   5. Asks the FixSuggestions module for a static_cast<> repair.
//   6. Appends a Finding to its results vector if the level is Medium or
//      High, otherwise drops it as noise.
//===----------------------------------------------------------------------===//

#ifndef IMPLICIT_ANALYZER_CONVERSION_VISITOR_H
#define IMPLICIT_ANALYZER_CONVERSION_VISITOR_H

#include "RiskModel.h"
#include "ContextAnalyzer.h"

#include "clang/AST/AST.h"
#include "clang/AST/ASTConsumer.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendAction.h"
#include "clang/Tooling/Tooling.h"

#include <vector>
#include <memory>

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// ConversionVisitor
//===----------------------------------------------------------------------===//
class ConversionVisitor
    : public clang::RecursiveASTVisitor<ConversionVisitor> {
public:
    ConversionVisitor(clang::ASTContext &Ctx, const RiskModel &Risk,
                      std::vector<Finding> &Results)
        : Ctx_(Ctx), Risk_(Risk), Ctxt_(Ctx), Results_(Results) {}

    /// Called by RecursiveASTVisitor for every ImplicitCastExpr in the TU.
    bool VisitImplicitCastExpr(clang::ImplicitCastExpr *Cast);

private:
    /// Classify an implicit cast into one of our ConversionKind buckets.
    ConversionKind classifyCast(const clang::ImplicitCastExpr *Cast) const;

    /// Is this cast worth analyzing?  We skip the avalanche of trivial casts
    /// the AST contains (LValueToRValue, NoOp, ArrayToPointerDecay, etc.).
    bool isInteresting(const clang::ImplicitCastExpr *Cast) const;

    /// Detect signed<->unsigned conversions (in either direction).
    static bool isSignednessChange(clang::QualType From, clang::QualType To);

    /// Detect narrowing integer conversions (e.g. long -> int).
    bool isNarrowing(clang::QualType From, clang::QualType To) const;

    clang::ASTContext       &Ctx_;
    const RiskModel         &Risk_;
    ContextAnalyzer          Ctxt_;
    std::vector<Finding>    &Results_;
};

//===----------------------------------------------------------------------===//
// AST consumer that drives the visitor over a translation unit.
//===----------------------------------------------------------------------===//
class ConversionASTConsumer : public clang::ASTConsumer {
public:
    ConversionASTConsumer(clang::ASTContext &Ctx, const RiskModel &Risk,
                          std::vector<Finding> &Results)
        : Visitor_(Ctx, Risk, Results) {}

    void HandleTranslationUnit(clang::ASTContext &Ctx) override {
        Visitor_.TraverseDecl(Ctx.getTranslationUnitDecl());
    }

private:
    ConversionVisitor Visitor_;
};

//===----------------------------------------------------------------------===//
// FrontendAction that ties everything together for libTooling.
//===----------------------------------------------------------------------===//
class ConversionFrontendAction : public clang::ASTFrontendAction {
public:
    ConversionFrontendAction(const RiskModel &Risk,
                             std::vector<Finding> &Results)
        : Risk_(Risk), Results_(Results) {}

    std::unique_ptr<clang::ASTConsumer>
    CreateASTConsumer(clang::CompilerInstance &CI,
                      llvm::StringRef File) override {
        return std::make_unique<ConversionASTConsumer>(
            CI.getASTContext(), Risk_, Results_);
    }

private:
    const RiskModel       &Risk_;
    std::vector<Finding>  &Results_;
};

//===----------------------------------------------------------------------===//
// Factory required by clang::tooling::ClangTool::run().
//===----------------------------------------------------------------------===//
class ConversionActionFactory
    : public clang::tooling::FrontendActionFactory {
public:
    ConversionActionFactory(const RiskModel &Risk,
                            std::vector<Finding> &Results)
        : Risk_(Risk), Results_(Results) {}

    std::unique_ptr<clang::FrontendAction> create() override {
        return std::make_unique<ConversionFrontendAction>(Risk_, Results_);
    }

private:
    const RiskModel       &Risk_;
    std::vector<Finding>  &Results_;
};

} // namespace implicit_analyzer

#endif // IMPLICIT_ANALYZER_CONVERSION_VISITOR_H
