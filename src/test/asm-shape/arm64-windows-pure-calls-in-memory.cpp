/* Microsoft's ABI passes the address of a class returned in memory as a parameter: a pure or const function
 * writes the object there, so its call stays where only that object is read
 * (doc/CODEGEN-miscompiles.md, 2026-12-30).
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: "?first@@YAHAEBUNumber@@@Z": \tbl\t"\?large@@YA
 * MATCH: "?second@@YAHAEBUMaker@@@Z": \tbl\t"\?make@Maker@@
 */
struct Number {
    int value;
    ~Number();
};
struct Plain {
    int value;
};
struct Maker {
    __attribute__((const)) Plain make(int) const;
};
__attribute__((pure)) Number large(const Number &a);

int first(const Number &a)
{
    return large(a).value;
}
int second(const Maker &maker)
{
    return maker.make(3).value;
}
