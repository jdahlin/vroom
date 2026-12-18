// Boost boost/test/detail/global_typedef.hpp:32: visibility attribute on
// an enumeration head (enum BOOST_SYMBOL_VISIBLE report_level).
// EXPECT: pass
enum __attribute__((__visibility__("default"))) report_level {
    INV_REPORT_LEVEL,
    CONFIRMATION_REPORT
};

int main()
{
    report_level r = CONFIRMATION_REPORT;
    return r == CONFIRMATION_REPORT ? 0 : 1;
}
