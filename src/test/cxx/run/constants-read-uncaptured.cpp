// [basic.def.odr]/4: a lambda or a local class that only reads the value of a
// constexpr variable of the function around it does not capture it, whatever
// its type is.
extern "C" void abort();

typedef int Lanes __attribute__((vector_size(16)));

static void check(bool right)
{
    if (!right)
        abort();
}

__attribute__((noinline)) static Lanes same(Lanes a, Lanes b)
{
    return a == b;
}
__attribute__((noinline)) static double sum(_Complex double c)
{
    return __real__ c + __imag__ c;
}

struct Holder {
    int before;
    Lanes lanes;
    _Complex double complex;
};
struct Base {
    int first, second;
    int get() const { return second; }
};

template <class T> __attribute__((noinline)) void elements(int i, bool first)
{
    struct Pair {
        T a[2];
    };
    constexpr Pair pair{{T(11), T(22)}};
    constexpr T one = T(1), two = T(2);
    auto element = [&](int k) { return static_cast<int>(pair.a[k]); };
    auto chosen = [&](bool q) { return static_cast<int>(q ? one : two); };
    struct Local {
        int element(int k) { return static_cast<int>(pair.a[k]); }
        int chosen(bool q) { return static_cast<int>(q ? one : two); }
    };
    check(sizeof element == 1 && sizeof chosen == 1);
    check(element(i) == 22 && element(i - 1) == 11);
    check(chosen(first) == 2 && chosen(!first) == 1);
    check(Local().element(i) == 22 && Local().chosen(first) == 2);
}

template <class T> __attribute__((noinline)) void vectors(Lanes given, bool take)
{
    constexpr Lanes lanes{T(1), T(2), T(3), T(4)}, zero{};
    constexpr _Complex double complex{1.5, 2.25};
    constexpr Holder holder{1, {5, 6, 7, 8}, {3, 4}};
    /* (read in one branch and after it) */
    auto compare = [&](auto input) {
        Lanes r{};
        if (take)
            r = same(input, lanes);
        return r + same(input, lanes) + same(input, zero);
    };
    auto parts = [&] { return sum(complex) + sum(holder.complex); };
    auto member = [&](int k) { return holder.lanes[k]; };
    struct Local {
        Lanes lanes_of() { return holder.lanes; }
        double parts() { return sum(complex); }
    };
    Lanes r = compare(given);
    check(r[0] == -2 && r[1] == -2 && r[2] == 0 && r[3] == -1);
    check(parts() == 10.75 && member(2) == 7);
    check(Local().lanes_of()[3] == 8 && Local().parts() == 3.75);
    check(sizeof parts == 1);
}

__attribute__((noinline)) void member_pointers(bool first)
{
    constexpr int (Base::*function)() const = &Base::get;
    constexpr int Base::*a = &Base::first, Base::*b = &Base::second;
    auto called = [&](Base x) { return (x.*function)(); };
    auto chosen = [&](Base x, bool q) { return x.*(q ? a : b); };
    check(called({1, 2}) == 2 && chosen({1, 2}, first) == 2 &&
          chosen({1, 2}, !first) == 1);
}

/* the potential results: of a subscript, its array's; of a comma, the right
   operand's; of a conditional, those of its last two operands */
__attribute__((noinline)) void potential_results(int i, bool first)
{
    struct Table {
        int a[2][2];
    };
    constexpr Table table{{{1, 2}, {3, 4}}};
    constexpr int row[2] = {1, 2};
    auto nested = [&](int k) { return table.a[k][1]; };
    auto reversed = [&](int k) { return k[row]; };
    auto conditional = [&](bool q) { return (q ? row : table.a[1])[1]; };
    auto comma = [&](int k) { return (k++, table).a[0][1]; };
    auto pointer = [&](int k) { return *(row + k); };
    auto reference = [&] {
        const int &bound = row[1];
        return bound;
    };
    check(sizeof nested == 1 && sizeof reversed == 1 &&
          sizeof conditional == 1 && sizeof comma == 1);
    check(sizeof pointer == sizeof(void *) &&
          sizeof reference == sizeof(void *));
    check(nested(i) == 4 && reversed(i) == 2 && conditional(first) == 4 &&
          comma(i) == 2 && pointer(i) == 2 && reference() == 2);
}

/* one with a mutable member is captured: its value may be another by then */
__attribute__((noinline)) void mutable_members()
{
    struct Counted {
        int value;
        mutable int count;
    };
    constexpr Counted counted{1, 2};
    counted.count = 9;
    auto value = [&] { return counted.value; };
    auto count = [&] { return counted.count; };
    check(sizeof value == sizeof(void *) && sizeof count == sizeof(void *));
    check(value() == 1 && count() == 9);
}

int main()
{
    mutable_members();
    potential_results(1, false);
    elements<int>(1, false);
    elements<double>(1, false);
#ifdef __FLT16_MANT_DIG__
    elements<_Float16>(1, false);
#endif
    elements<__int128>(1, false);
    elements<long double>(1, false);
#if __BITINT_MAXWIDTH__ >= 200
    elements<_BitInt(200)>(1, false);
#endif
    vectors<int>(Lanes{1, 2, 9, 0}, true);
    member_pointers(false);
}
