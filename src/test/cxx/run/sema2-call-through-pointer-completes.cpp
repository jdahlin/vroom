/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-call-through-pointer-completes-other.cpp */
/* cxx-run-requires: os!=windows */
/* [expr.call]/23: a call through a pointer, which alone completes its
   return type */
template <int N> struct Made {
    int value;
    Made() : value(N) {}
    Made(const Made &other) : value(other.value) {}
    ~Made() {}
};
extern Made<4> (*made)();

int main()
{
    return made().value != 4;
}
