/* [temp.inst]/3, [class.mem]/15: a member class of a class template whose
   data members have the template's own type is defined with the
   specialization complete (libc++'s __support/big_int.h BigInt::Division). */
template <int N> struct Big {
    struct Division {
        Big quotient{};
        Big remainder{};
        int steps = N;
    };
    int v = N;
    Division divide(int by) const
    {
        Division d;
        d.quotient.v = v / by;
        d.remainder.v = v % by;
        return d;
    }
    Division *pointer = nullptr;
};

int main()
{
    Big<7> b;
    auto d = b.divide(2);
    if (d.quotient.v != 3 || d.remainder.v != 1 || d.steps != 7)
        return 1;
    if (sizeof(Big<7>::Division) < 2 * sizeof(Big<7>))
        return 2;
    return 0;
}
