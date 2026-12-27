/* sema2-call-through-pointer-completes.cpp's definitions */
template <int N> struct Made {
    int value;
    Made() : value(N) {}
    Made(const Made &other) : value(other.value) {}
    ~Made() {}
};
static Made<4> make()
{
    return Made<4>();
}
Made<4> (*made)() = make;
