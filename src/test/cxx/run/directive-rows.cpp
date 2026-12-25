//% test run
//% tags directives
//% parametrize (std, value)
//%   c++17 17
//%   c++20 20
//% requires abi=lp64
//% flags -std=${std} -DVALUE=${value}
//% xfail bug=T-0 when=os:nowhere
/* One program, a case per parametrize row: __cplusplus names the standard of
 * the row's flags (src/bin/vtest/directive.h). */
int main()
{
    if (VALUE == 17)
        return __cplusplus == 201703L ? 0 : 1;
    return __cplusplus == 202002L ? 0 : 1;
}
