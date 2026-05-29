//===----------------------------------------------------------------------===//
// ConversionVisitor.cpp
//
// Implements the RecursiveASTVisitor that fires on every ImplicitCastExpr
// and feeds the findings pipeline.
//===----------------------------------------------------------------------===//

#include "ConversionVisitor.h"
#include "FixSuggestions.h"

#include "clang/AST/Type.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Lex/Lexer.h"

using namespace clang;

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// isInteresting -- filter out the structural casts that crowd the AST.
//
// Clang inserts an ImplicitCastExpr for virtually every l-to-r value load,
// array decay, function-to-pointer decay, etc.  None of those are user-
// observable type conversions, so we skip them.
//===----------------------------------------------------------------------===//
bool ConversionVisitor::isInteresting(const ImplicitCastExpr *Cast) const {
    if (!Cast) return false;

    // Skip casts that originate in system headers or have invalid locations.
    SourceLocation Loc = Cast->getExprLoc();
    if (Loc.isInvalid()) return false;
    const SourceManager &SM = Ctx_.getSourceManager();
    if (SM.isInSystemHeader(Loc)) return false;

    switch (Cast->getCastKind()) {
        case CK_LValueToRValue:
        case CK_NoOp:
        case CK_ArrayToPointerDecay:
        case CK_FunctionToPointerDecay:
        case CK_NullToPointer:
        case CK_BitCast:
        case CK_ToVoid:
        case CK_BuiltinFnToFnPtr:
        case CK_NonAtomicToAtomic:
        case CK_AtomicToNonAtomic:
        case CK_UserDefinedConversion:
        case CK_ConstructorConversion:
            return false;
        default:
            break;
    }

    return true;
}

//===----------------------------------------------------------------------===//
// isSignednessChange -- both sides are integral, one signed and one unsigned.
//===----------------------------------------------------------------------===//
bool ConversionVisitor::isSignednessChange(QualType From, QualType To) {
    if (!From->isIntegerType() || !To->isIntegerType()) return false;
    if (From->isBooleanType() || To->isBooleanType())   return false;
    return From->isSignedIntegerType() != To->isSignedIntegerType();
}

//===----------------------------------------------------------------------===//
// isNarrowing -- the destination integer type holds fewer bits than the
// source.  We use the ASTContext to query type sizes in bits.
//===----------------------------------------------------------------------===//
bool ConversionVisitor::isNarrowing(QualType From, QualType To) const {
    if (!From->isIntegerType() || !To->isIntegerType()) return false;
    if (To->isBooleanType()) return false;
    uint64_t FromBits = Ctx_.getTypeSize(From);
    uint64_t ToBits   = Ctx_.getTypeSize(To);
    return ToBits < FromBits;
}

//===----------------------------------------------------------------------===//
// classifyCast -- map a Clang CastKind + the involved types into one of our
// high-level ConversionKind buckets.
//===----------------------------------------------------------------------===//
ConversionKind
ConversionVisitor::classifyCast(const ImplicitCastExpr *Cast) const {
    QualType From = Cast->getSubExpr()->getType().getCanonicalType();
    QualType To   = Cast->getType().getCanonicalType();
    CastKind Kind = Cast->getCastKind();

    // Float -> int. ------------------------------------------------------
    if (Kind == CK_FloatingToIntegral) {
        return ConversionKind::FloatToInt;
    }

    // Int -> bool.  Note: BooleanCasts cover both integer and float.
    if (Kind == CK_IntegralToBoolean) {
        return ConversionKind::IntToBool;
    }
    if (Kind == CK_FloatingToBoolean) {
        return ConversionKind::IntToBool; // semantically the same hazard
    }

    // Floating-point precision (double -> float).
    if (Kind == CK_FloatingCast) {
        if (Ctx_.getTypeSize(To) < Ctx_.getTypeSize(From))
            return ConversionKind::PrecisionLoss;
        return ConversionKind::Widening;
    }

    // Int -> float.  Generally safe but flag huge ranges as precision loss.
    if (Kind == CK_IntegralToFloating) {
        return ConversionKind::Widening;
    }

    // Enum -> int.  Clang typically uses CK_IntegralCast for these but the
    // source type reveals the truth.
    if (From->isEnumeralType() && To->isIntegerType()) {
        return ConversionKind::EnumToInt;
    }

    // Integral cast between two integer types.  Differentiate signedness
    // change vs narrowing vs widening.
    if (Kind == CK_IntegralCast) {
        if (isSignednessChange(From, To)) {
            // Narrowing AND signedness change both happening: report the
            // worse of the two -- narrowing is graver.
            if (isNarrowing(From, To))
                return ConversionKind::NarrowingInt;
            return ConversionKind::SignedUnsigned;
        }
        if (isNarrowing(From, To))
            return ConversionKind::NarrowingInt;
        return ConversionKind::Widening;
    }

    return ConversionKind::Other;
}

//===----------------------------------------------------------------------===//
// VisitImplicitCastExpr -- the visitor entry point.
//===----------------------------------------------------------------------===//
bool ConversionVisitor::VisitImplicitCastExpr(ImplicitCastExpr *Cast) {
    if (!isInteresting(Cast)) return true;

    ConversionKind kind = classifyCast(Cast);
    if (kind == ConversionKind::Other || kind == ConversionKind::Widening) {
        // Only widening of *narrow* types into wider ones is genuinely safe;
        // we still skip the whole 'Other' bucket below.  Widening is kept
        // only if it lands in a very risky context, so check context first.
        // For simplicity we drop both here -- low-noise mode.
        return true;
    }

    ConversionContext ctx = Ctxt_.classify(Cast);

    int convScore = Risk_.scoreFor(kind);
    int ctxScore  = Risk_.scoreFor(ctx);
    int total     = convScore + ctxScore;
    RiskLevel level = Risk_.levelFor(total);

    if (level == RiskLevel::Low) return true;

    // ----- Build the Finding object. -----------------------------------
    Finding F;
    const SourceManager &SM = Ctx_.getSourceManager();
    SourceLocation Loc = Cast->getExprLoc();
    PresumedLoc PLoc = SM.getPresumedLoc(Loc);
    if (PLoc.isValid()) {
        F.file   = PLoc.getFilename();
        F.line   = PLoc.getLine();
        F.column = PLoc.getColumn();
    }
    // End location of the cast's source range.
    SourceLocation EndLoc = Cast->getEndLoc();
    PresumedLoc EPLoc = SM.getPresumedLoc(EndLoc);
    if (EPLoc.isValid()) {
        F.endLine   = EPLoc.getLine();
        F.endColumn = EPLoc.getColumn();
    }
    F.inMacro = Loc.isMacroID();

    PrintingPolicy PP(Ctx_.getLangOpts());
    PP.SuppressTagKeyword = true;

    QualType FromQT = Cast->getSubExpr()->getType().getCanonicalType();
    QualType ToQT   = Cast->getType().getCanonicalType();

    F.fromType        = Cast->getSubExpr()->getType().getAsString(PP);
    F.toType          = Cast->getType().getAsString(PP);
    F.kind            = kind;
    F.context         = ctx;
    F.conversionScore = convScore;
    F.contextScore    = ctxScore;
    F.riskScore       = total;
    F.riskLevel       = level;

    // ---- Rich AST metadata --------------------------------------------
    F.castKind          = clang::CastExpr::getCastKindName(Cast->getCastKind());
    F.parentNode        = Ctxt_.immediateParent(Cast);
    F.parentChain       = Ctxt_.parentChain(Cast);
    F.enclosingFunction = Ctxt_.enclosingFunction(Cast);
    if (FromQT->isIntegerType() || FromQT->isFloatingType())
        F.fromWidthBits = (unsigned)Ctx_.getTypeSize(FromQT);
    if (ToQT->isIntegerType() || ToQT->isFloatingType())
        F.toWidthBits = (unsigned)Ctx_.getTypeSize(ToQT);
    F.fromSigned = FromQT->isSignedIntegerType();
    F.toSigned   = ToQT->isSignedIntegerType();

    // Snippet (best-effort; macros and synthetic nodes may yield empty).
    {
        CharSourceRange Range =
            CharSourceRange::getTokenRange(Cast->getSourceRange());
        auto Snip = Lexer::getSourceText(Range, SM, Ctx_.getLangOpts());
        F.snippet = Snip.str();
    }

    F.fixSuggestion = FixSuggestions::buildText(Cast, Ctx_);
    F.humanMessage  = FixSuggestions::humanMessage(F);

    Results_.push_back(std::move(F));
    return true;
}

} // namespace implicit_analyzer
