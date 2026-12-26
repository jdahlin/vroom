/* cxx-run-flags: -std=c++20 */
/* [dcl.init.aggr]/4.2: "is initialized with the brace-or-equal-initializer of the corresponding
   designated-initializer-clause": .m{...} is direct-list-initialization, for which an explicit constructor or
   conversion function serves, .m = {...} copy-list-initialization */
struct Handle {
    int value;
    explicit Handle(int v) : value(v) {}
};
struct Pair {
    int sum;
    explicit Pair(int a, int b) : sum(a + b) {}
};
struct Default {
    int value;
    explicit Default() : value(11) {}
};
struct Number {
    explicit operator int() const { return 9; }
};
struct Options {
    Handle handle;
    Pair pair;
    int count;
    int list[2];
    Handle handles[2];
};
struct Made {
    Default one;
};
struct Variant {
    int before;
    union {
        Handle handle;
        int plain;
    };
};
template <class T> concept Direct = requires(T t) { Options{.handle{t}, .pair{1, 2}, .handles{Handle(1), Handle(2)}}; };
template <class T> concept Copied = requires(T t) { Options{.handle = {t}, .pair{1, 2}, .handles{Handle(1), Handle(2)}}; };
static_assert(Direct<int> && !Direct<int *>);
static_assert(!Copied<int> && Copied<Handle>);
template <class T> int sum(T t)
{
    Options o{.handle{t}, .pair{t, t}, .handles{Handle(t), Handle(t)}};
    return o.handle.value + o.pair.sum + o.handles[1].value;
}
static int taken(const Options &o) { return o.handle.value; }
int main()
{
    Options o{.handle{1}, .pair{2, 3}, .count{Number()}, .list{4, 5}, .handles{Handle(6), Handle(7)}};
    if (o.handle.value != 1 || o.pair.sum != 5 || Made{.one{}}.one.value != 11 || o.count != 9 || o.list[1] != 5 ||
        o.handles[1].value != 7)
        return 1;
    Variant v{.before = 1, .handle{8}};
    if (v.before != 1 || v.handle.value != 8)
        return 2;
    if (taken({.handle{3}, .pair{1, 1}, .handles{Handle(0), Handle(0)}}) != 3)
        return 3;
    return sum(2) != 8;
}
