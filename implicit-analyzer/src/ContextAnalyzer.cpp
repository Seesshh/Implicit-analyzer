//===----------------------------------------------------------------------===//
// ContextAnalyzer.cpp
//
// Walks the dynamic AST parent chain to determine the syntactic role of a
// conversion site.
//
// Key Clang API: ASTContext::getParents(Node) returns a
// llvm::ArrayRef<DynTypedNode> -- there can be multiple parents in macro
// expansions, but the first is overwhelmingly the right answer.
//===----------------------------------------------------------------------===//

#include "ContextAnalyzer.h"

#include "clang/AST/Stmt.h"
#include "clang/AST/Decl.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/ParentMapContext.h"

#include <vector>
#include <string>

using namespace clang;

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// Helpers for spotting "allocation-like" callees by name.  We can't easily
// know that a function returns memory, but well-known allocator names are
// strong heuristics that the integer argument is a *size*.
//===----------------------------------------------------------------------===//
static bool isAllocationCallee(const FunctionDecl *FD) {
    if (!FD) return false;
    auto name = FD->getNameAsString();
    return name == "malloc" || name == "calloc"  || name == "realloc"
        || name == "alloca" || name == "memcpy"  || name == "memmove"
        || name == "memset" || name == "operator new";
}

//===----------------------------------------------------------------------===//
// Helpers for detecting logging-style call sites where a conversion is
// usually benign.
//===----------------------------------------------------------------------===//
static bool isLoggingCallee(const FunctionDecl *FD) {
    if (!FD) return false;
    auto name = FD->getNameAsString();
    return name == "printf"   || name == "fprintf" || name == "sprintf"
        || name == "snprintf" || name == "puts"    || name == "fputs"
        || name == "perror";
}

//===----------------------------------------------------------------------===//
// classify -- the entry point.  We walk up to kMaxDepth parents looking for
// the closest AST node that tells us something useful.  The first hit wins,
// which gives a natural "innermost context dominates" semantic.
//===----------------------------------------------------------------------===//
ConversionContext ContextAnalyzer::classify(const Expr *Cast) const {
    if (!Cast) return ConversionContext::Unknown;

    const DynTypedNode *current = nullptr;
    DynTypedNode node = DynTypedNode::create(*Cast);
    current = &node;

    for (int depth = 0; depth < kMaxDepth; ++depth) {
        auto parents = Ctx_.getParents(*current);
        if (parents.empty())
            return ConversionContext::Unknown;

        const DynTypedNode &parent = parents[0];

        // ---- Array subscript: highest-priority context. -----------------
        if (const auto *ASE = parent.get<ArraySubscriptExpr>()) {
            // Only count this if our cast is the index, not the array base.
            // The index is the second child of ArraySubscriptExpr.
            if (ASE->getIdx() == Cast ||
                ASE->getIdx()->IgnoreParenImpCasts() ==
                    Cast->IgnoreParenImpCasts()) {
                return ConversionContext::ArrayIndex;
            }
        }

        // ---- Loop bounds. -----------------------------------------------
        if (const auto *FS = parent.get<ForStmt>()) {
            if (FS->getCond() && FS->getCond()->IgnoreParenImpCasts() ==
                                     Cast->IgnoreParenImpCasts())
                return ConversionContext::LoopBound;
            // The init/inc sub-expressions are also loop-bound-ish.
            return ConversionContext::LoopBound;
        }
        if (parent.get<WhileStmt>() || parent.get<DoStmt>()) {
            return ConversionContext::LoopBound;
        }

        // ---- Switch condition: enum-to-int lands here (spec). -----------
        if (const auto *SS = parent.get<SwitchStmt>()) {
            (void)SS;
            return ConversionContext::SwitchCondition;
        }

        // ---- Branch conditions (if / ?:). -------------------------------
        if (parent.get<IfStmt>() || parent.get<ConditionalOperator>()) {
            return ConversionContext::BranchCondition;
        }

        // ---- Function calls. --------------------------------------------
        if (const auto *Call = parent.get<CallExpr>()) {
            const FunctionDecl *FD = Call->getDirectCallee();
            if (isAllocationCallee(FD))
                return ConversionContext::MemoryAllocation;
            if (isLoggingCallee(FD))
                return ConversionContext::Logging;
            return ConversionContext::ApiBoundary;
        }

        // ---- Return statements cross an API boundary too. ---------------
        if (parent.get<ReturnStmt>()) {
            return ConversionContext::ApiBoundary;
        }

        // ---- Arithmetic / assignment / comparison. ----------------------
        if (const auto *Bin = parent.get<BinaryOperator>()) {
            if (Bin->isAssignmentOp() || Bin->isCompoundAssignmentOp())
                return ConversionContext::ApiBoundary; // crosses storage
            if (Bin->isComparisonOp())
                // Sign-compare bugs live here (spec: sign changes in
                // comparisons).  Distinct from generic branch conditions.
                return ConversionContext::Comparison;
            if (Bin->isAdditiveOp() || Bin->isMultiplicativeOp() ||
                Bin->isShiftOp()    || Bin->isBitwiseOp())
                return ConversionContext::Arithmetic;
        }
        if (parent.get<CompoundAssignOperator>()) {
            return ConversionContext::Arithmetic;
        }

        // ---- Variable initializer:  T x = <cast>; ----------------------
        // VarDecl is a Decl, not a Stmt, so it shows up via the
        // DynTypedNode's get<Decl>() path.
        if (const auto *VD = parent.get<VarDecl>()) {
            if (VD->hasInit()) {
                return ConversionContext::Initialization;
            }
        }

        // Climb one more level.
        node = parent;
        current = &node;
    }

    return ConversionContext::Unknown;
}

//===----------------------------------------------------------------------===//
// parentChain -- builds "ForStmt > BinaryOperator > ImplicitCastExpr" by
// walking parents up to kMaxDepth.  Handy metadata for the frontend so the
// user can see exactly where in the AST the cast sits.
//===----------------------------------------------------------------------===//
std::string ContextAnalyzer::parentChain(const Expr *Cast) const {
    if (!Cast) return "";
    std::vector<std::string> chain;
    chain.push_back(Cast->getStmtClassName());

    DynTypedNode node = DynTypedNode::create(*Cast);
    for (int depth = 0; depth < kMaxDepth; ++depth) {
        auto parents = Ctx_.getParents(node);
        if (parents.empty()) break;
        const DynTypedNode &parent = parents[0];

        const char *name = nullptr;
        if (const Stmt *S = parent.get<Stmt>())
            name = S->getStmtClassName();
        else if (parent.get<VarDecl>())
            name = "VarDecl";
        else if (const Decl *D = parent.get<Decl>())
            name = D->getDeclKindName();

        if (name)
            chain.push_back(name);
        else
            break;

        node = parent;
    }

    // Reverse so the outermost ancestor is first.
    std::string out;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        if (!out.empty()) out += " > ";
        out += *it;
    }
    return out;
}

//===----------------------------------------------------------------------===//
// immediateParent -- the class name of the cast's direct parent.
//===----------------------------------------------------------------------===//
std::string ContextAnalyzer::immediateParent(const Expr *Cast) const {
    if (!Cast) return "";
    DynTypedNode node = DynTypedNode::create(*Cast);
    auto parents = Ctx_.getParents(node);
    if (parents.empty()) return "";
    const DynTypedNode &parent = parents[0];
    if (const Stmt *S = parent.get<Stmt>())
        return S->getStmtClassName();
    if (parent.get<VarDecl>())
        return "VarDecl";
    if (const Decl *D = parent.get<Decl>())
        return D->getDeclKindName();
    return "";
}

//===----------------------------------------------------------------------===//
// enclosingFunction -- climb until we hit a FunctionDecl, return its name.
//===----------------------------------------------------------------------===//
std::string ContextAnalyzer::enclosingFunction(const Expr *Cast) const {
    if (!Cast) return "";
    DynTypedNode node = DynTypedNode::create(*Cast);
    for (int depth = 0; depth < kMaxDepth * 3; ++depth) {
        auto parents = Ctx_.getParents(node);
        if (parents.empty()) break;
        const DynTypedNode &parent = parents[0];
        if (const auto *FD = parent.get<FunctionDecl>())
            return FD->getNameAsString();
        node = parent;
    }
    return "";
}

} // namespace implicit_analyzer
