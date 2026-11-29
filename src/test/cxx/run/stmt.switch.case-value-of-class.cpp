/* [stmt.switch]/2, [expr.const]/10: a case constant of a class with a
   constexpr conversion function to an enumeration */
struct representation {
    enum value_type { word32, word64 };
    value_type v;
    constexpr representation(value_type v) : v(v) {}
    constexpr operator value_type() const
    {
        return v;
    }
    static constexpr representation word()
    {
        return word32;
    }
    static constexpr representation wide()
    {
        return word64;
    }
    int bits() const
    {
        switch (v) {
        case word():
            return 32;
        case wide():
            return 64;
        }
        return 0;
    }
};

int main()
{
    return representation::word().bits() != 32 ||
           representation::wide().bits() != 64;
}
