// examples/dangerous.cpp
//
// A compendium of dangerous implicit conversions.  Run the analyzer against
// this file to see HIGH and MEDIUM findings:
//
//   ./implicit-analyzer examples/dangerous.cpp --
//
// Each function below isolates one class of hazard.

#include <cstdio>
#include <cstdlib>
#include <cstring>

// ---------------------------------------------------------------------------
// 1) float -> int truncation in a *loop bound*.  Catastrophic: the loop's
//    upper bound is silently rounded, so the loop may run far too many or
//    far too few iterations.
// ---------------------------------------------------------------------------
void float_loop_bound(double scale) {
    int data[100];
    // The 'scale' here ends up implicitly converted to int.
    for (int i = 0; i < scale; ++i) {        // <-- HIGH
        data[i] = i;
    }
}

// ---------------------------------------------------------------------------
// 2) float -> int as an *array index*.  Even if the float is in range, the
//    fractional part is silently truncated, hiding off-by-one bugs.
//    (C++ rejects 'data[double]' outright, but a comma/conditional gives
//    Clang an Expr that triggers an ImplicitCastExpr just the same.)
// ---------------------------------------------------------------------------
int array_index_truncation(double idx, int fallback) {
    int data[100] = {0};
    int i = idx;                              // <-- HIGH narrowing
    return data[i + fallback];                // <-- index arithmetic
}

// ---------------------------------------------------------------------------
// 3) Signed/unsigned comparison.  The signed -1 is converted to a huge
//    unsigned, so the branch is taken when callers don't expect it.
// ---------------------------------------------------------------------------
bool signed_unsigned_compare(int n) {
    unsigned int limit = 10u;
    if (n < limit) {                          // <-- HIGH (branch context)
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// 4) Narrowing long -> int when passing to an API.
// ---------------------------------------------------------------------------
void api_narrowing(long big) {
    extern void consume_int(int);
    consume_int(big);                         // <-- HIGH (API boundary)
}

// ---------------------------------------------------------------------------
// 5) Enum -> int.  Strips the type information that makes enums valuable.
// ---------------------------------------------------------------------------
enum Color { Red, Green, Blue };
int enum_to_int_arith() {
    Color c = Green;
    return c + 1;                             // <-- MEDIUM (arithmetic)
}

// 5b) Enum -> int in a SWITCH condition (spec calls this out specifically).
//     The switch silently promotes the enum to int; adding a new enumerator
//     without a matching case becomes an invisible fall-through.
const char *enum_in_switch(Color c) {
    switch (c + 0) {                          // <-- enum->int in switch
        case Red:   return "red";
        case Green: return "green";
        default:    return "?";
    }
}

// ---------------------------------------------------------------------------
// 6) Hidden narrowing in malloc().  This is *the* classic 32-bit memory bug.
// ---------------------------------------------------------------------------
void *alloc_with_narrowing(long count) {
    return std::malloc(count * 4);            // long -> size_t change
                                              // <-- MEDIUM/HIGH
}

// ---------------------------------------------------------------------------
// 7) Double -> float precision loss.
// ---------------------------------------------------------------------------
float precision_loss(double pi) {
    float f = pi;                             // <-- MEDIUM if in API/arith
    return f;
}

// ---------------------------------------------------------------------------
// 8) Int -> bool truncation in a branch.
// ---------------------------------------------------------------------------
void int_to_bool(int flags) {
    if (flags) {                              // <-- MEDIUM
        std::printf("set\n");
    }
}

int main() {
    float_loop_bound(99.7);
    array_index_truncation(3.9, 0);
    signed_unsigned_compare(-1);
    api_narrowing(0x7FFFFFFFFFL);
    enum_to_int_arith();
    enum_in_switch(Green);
    alloc_with_narrowing(1024);
    precision_loss(3.141592653589793);
    int_to_bool(42);
    return 0;
}
