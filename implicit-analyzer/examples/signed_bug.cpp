// examples/signed_bug.cpp
//
// A focused reproduction of the most expensive class of integer bug in
// real-world C/C++ codebases: silent signed<->unsigned conversion at
// branch and loop boundaries.
//
// The functions below all "work" on small inputs and break catastrophically
// when negative or large unsigned values appear.  The analyzer flags every
// one of them.

#include <cstddef>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------------------
// classic loop with size_t/int mismatch
// ---------------------------------------------------------------------------
int sum_first_n(const int *data, int n) {
    int total = 0;
    // strlen returns size_t; n is int.  Comparing them mixes signedness.
    for (size_t i = 0; i < (size_t)n; ++i) {
        total += data[i];
    }
    // The real bug is below: negative n becomes a huge unsigned.
    for (std::size_t i = 0; i < n; ++i) {   // <-- signed -> unsigned
        total += data[i];                    //     in loop bound
    }
    return total;
}

// ---------------------------------------------------------------------------
// memcpy with a signed length
// ---------------------------------------------------------------------------
void copy_buffer(char *dst, const char *src, int len) {
    // memcpy takes size_t; a negative len is silently re-interpreted.
    std::memcpy(dst, src, len);              // <-- signed -> unsigned
}                                            //     in memory allocation

// ---------------------------------------------------------------------------
// array index from a signed expression that should never be negative
// ---------------------------------------------------------------------------
int lookup(const unsigned table[256], int key) {
    return table[key];                       // signed key implicitly
                                             // promoted to size_t.
}

// ---------------------------------------------------------------------------
// branch with signed/unsigned comparison
// ---------------------------------------------------------------------------
bool out_of_range(int i, unsigned limit) {
    return i >= limit;                       // <-- signed -> unsigned
}                                            //     in branch condition

int main() {
    int data[10] = {1,2,3,4,5,6,7,8,9,10};
    sum_first_n(data, -1);                   // boom

    char dst[16] = {};
    copy_buffer(dst, "hello", -1);           // boom: 4 GiB copy attempt

    unsigned table[256] = {};
    lookup(table, -5);                       // wraps to giant index

    out_of_range(-1, 10u);                   // returns true unexpectedly
    return 0;
}
