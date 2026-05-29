//===----------------------------------------------------------------------===//
// FixSuggestions.cpp
//===----------------------------------------------------------------------===//

#include "FixSuggestions.h"

#include "clang/AST/PrettyPrinter.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Lex/Lexer.h"

using namespace clang;

namespace implicit_analyzer {

//===----------------------------------------------------------------------===//
// Recover the textual form of the *sub-expression* that an ImplicitCastExpr
// wraps.  We use Lexer::getSourceText on the CharSourceRange of the
// sub-expression because the AST itself doesn't store the original spelling.
//===----------------------------------------------------------------------===//
static std::string sourceTextOf(const Expr *E, ASTContext &Ctx) {
    if (!E) return "";
    const SourceManager &SM = Ctx.getSourceManager();
    const LangOptions  &LO = Ctx.getLangOpts();
    CharSourceRange Range =
        CharSourceRange::getTokenRange(E->getSourceRange());
    auto Text = Lexer::getSourceText(Range, SM, LO);
    return Text.str();
}

//===----------------------------------------------------------------------===//
// buildText -- "static_cast<int>(x)"
//===----------------------------------------------------------------------===//
std::string FixSuggestions::buildText(const ImplicitCastExpr *Cast,
                                      ASTContext &Ctx) {
    if (!Cast) return "";

    QualType ToType = Cast->getType();

    // Print the destination type using LangOpts so we get e.g. "unsigned int"
    // rather than "unsigned" alone.
    PrintingPolicy PP(Ctx.getLangOpts());
    PP.SuppressTagKeyword     = true;
    PP.SuppressScope          = false;
    PP.AnonymousTagLocations  = false;

    std::string ToStr = ToType.getAsString(PP);

    const Expr *Sub = Cast->getSubExpr();
    std::string SubText = sourceTextOf(Sub, Ctx);
    if (SubText.empty())
        SubText = "expr";

    return "static_cast<" + ToStr + ">(" + SubText + ")";
}

//===----------------------------------------------------------------------===//
// buildHint -- the same repair, expressed as a FixItHint suitable for the
// real DiagnosticsEngine.
//===----------------------------------------------------------------------===//
FixItHint FixSuggestions::buildHint(const ImplicitCastExpr *Cast,
                                    ASTContext &Ctx) {
    if (!Cast) return {};

    CharSourceRange Range =
        CharSourceRange::getTokenRange(Cast->getSourceRange());
    return FixItHint::CreateReplacement(Range, buildText(Cast, Ctx));
}

//===----------------------------------------------------------------------===//
// humanMessage -- a one-line, English description of the hazard.  Used by
// the terminal reporter to give users actionable context.
//===----------------------------------------------------------------------===//
std::string FixSuggestions::humanMessage(const Finding &F) {
    std::string conv = RiskModel::toString(F.kind);
    std::string ctx  = RiskModel::toString(F.context);
    std::string msg;

    switch (F.kind) {
        case ConversionKind::FloatToInt:
            msg = "Implicit floating-point to integer conversion ("
                  + F.fromType + " -> " + F.toType
                  + ") truncates the fractional part";
            break;
        case ConversionKind::SignedUnsigned:
            msg = "Implicit signedness change between "
                  + F.fromType + " and " + F.toType
                  + " may reinterpret negative values";
            break;
        case ConversionKind::NarrowingInt:
            msg = "Implicit narrowing integer conversion from "
                  + F.fromType + " to " + F.toType
                  + " may discard high-order bits";
            break;
        case ConversionKind::EnumToInt:
            msg = "Implicit enum-to-integer conversion ("
                  + F.fromType + " -> " + F.toType
                  + ") loses type intent";
            break;
        case ConversionKind::PrecisionLoss:
            msg = "Implicit floating-point precision loss ("
                  + F.fromType + " -> " + F.toType + ")";
            break;
        case ConversionKind::IntToBool:
            msg = "Implicit integer-to-bool conversion collapses all "
                  "non-zero values to true";
            break;
        case ConversionKind::Widening:
            msg = "Widening conversion from " + F.fromType
                  + " to " + F.toType;
            break;
        default:
            msg = "Implicit conversion from " + F.fromType
                  + " to " + F.toType;
            break;
    }

    msg += " in " + ctx + " context.";
    return msg;
}

} // namespace implicit_analyzer
