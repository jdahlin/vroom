// [expr.ass], [intro.object]/8: assigning an empty class stores no byte, also
// when the left operand is a reference a call returns: the object may be a
// [[no_unique_address]] member sharing its byte with another one.  libc++'s
// (ABI 2) hash table move-assigns its hasher as __hash_function() =
// std::move(__u.__hash_function()); vcc stored the byte, the low one of the
// table's size, and V8's profiler freed its code entries twice.
static int calls;
template <class T> T &&move_it(T &t) { return static_cast<T &&>(t); }
struct hasher {
    unsigned long long operator()(int x) const { return static_cast<unsigned long long>(x); }
};
struct table {
    unsigned long long size;
    [[no_unique_address]] hasher h;
    hasher &hash_function()
    {
        calls++;
        return h;
    }
};
hasher &other_hasher(table &t)
{
    calls += 10;
    return t.h;
}
int main()
{
    table a{0x1122334455667788ull, {}}, b{0x99, {}};
    a.hash_function() = move_it(b.h);
    if (a.size != 0x1122334455667788ull || calls != 1)
        return 1;
    a.hash_function() = other_hasher(b);
    if (a.size != 0x1122334455667788ull || calls != 12)
        return 2;
    hasher &r = (a.hash_function() = b.h);
    return &r != &a.h || calls != 13 || a.size != 0x1122334455667788ull;
}
