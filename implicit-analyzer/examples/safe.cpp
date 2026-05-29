// examples/safe.cpp
//
// The same kinds of computations as dangerous.cpp, but written with explicit
// static_cast<>s and matching types so the analyzer produces no MEDIUM/HIGH
// findings.

#include <cstdio>
#include <cstdlib>
#include <cstddef>

// 1) Explicit narrowing.
void explicit_loop_bound(double scale) {
    int data[100];
    int upper = static_cast<int>(scale);
    for (int i = 0; i < upper; ++i) {
        data[i] = i;
    }
}

// 2) Index is already an int.
int safe_index(int idx) {
    int data[100] = {0};
    return data[idx];
}

// 3) Same signedness on both sides.
bool safe_compare(int n) {
    int limit = 10;
    return n < limit;
}

// 4) API takes a long, so no narrowing.
extern void consume_long(long);
void safe_api(long big) {
    consume_long(big);
}

// 5) Enum used as an enum, not arithmetic.
enum class Color { Red, Green, Blue };
Color flip(Color c) {
    return (c == Color::Red) ? Color::Blue : Color::Red;
}

// 6) Allocation uses size_t throughout.
void *safe_alloc(std::size_t count) {
    return std::malloc(count * 4);
}

// 7) Use double everywhere.
double precise_compute(double pi) {
    return pi * 2.0;
}

// 8) Explicit bool conversion.
void explicit_bool(int flags) {
    if (flags != 0) {
        std::printf("set\n");
    }
}

int main() {
    explicit_loop_bound(99.7);
    safe_index(3);
    safe_compare(-1);
    safe_api(0x7FFFFFFFFFL);
    flip(Color::Red);
    safe_alloc(1024);
    precise_compute(3.141592653589793);
    explicit_bool(42);
    return 0;
}
