/* A pure function's result object is written by the call, also where Microsoft's ABI passes its
 * address as a parameter: a member function's, and on arm64 that of a class no register returns
 * (doc/CODEGEN-miscompiles.md, 2026-12-30).
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: "?first@@YAHAEBUNumber@@@Z": \tbl\t"\?large@@YA\?AUNumber@@AEBU1@@Z"
 * MATCH: "?second@@YAHAEBUMaker@@@Z": \tbl\t"\?make@Maker@@QEBA\?AUNumber@@XZ"
 */
struct Number {
    int value;
    ~Number();
};
struct Maker {
    __attribute__((pure)) Number make() const;
};
__attribute__((pure)) Number large(const Number &a);

int first(const Number &a)
{
    return large(a).value;
}
int second(const Maker &a)
{
    return a.make().value;
}
