/* cxx-run-flags: -std=c++20 */
/* [class.ctor]/5: const semantics "are not applied on an object under construction", also when it is
   a member of an element of a constant array or of a const member (OpenTTD's engine tables) */
template <class Impl> struct Base {
    int d;
    constexpr Base() : d(0) {}
    constexpr Impl &set(int v)
    {
        d |= v;
        return static_cast<Impl &>(*this);
    }
};
struct Bits : Base<Bits> {
    constexpr Bits() {}
    constexpr Bits(int v) { this->set(v); }
};
struct Entry {
    int a;
    Bits b;
};
struct Holder {
    const Entry e;
    const Bits row[2];
};
constexpr Entry entries[] = {{1, {2}}, {2, {3}}};
constexpr Holder holder = {{1, 4}, {5, 6}};
static_assert(entries[1].b.d == 3);
static_assert(holder.e.b.d == 4 && holder.row[1].d == 6);

/* (constructed, it is const again) */
constexpr bool modifies()
{
    struct Counts {
        const int n[2] = {1, 2};
        int m = 0;
        constexpr Counts() { m = n[1]; }
    };
    Counts c;
    c.m++;
    return c.m == 3;
}
static_assert(modifies());

int main()
{
    if (entries[0].b.d != 2 || holder.row[0].d != 5)
        return 1;
    return 0;
}
