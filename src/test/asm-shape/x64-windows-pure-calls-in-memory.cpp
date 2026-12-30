/* A pure function's result object is written by the call, also where Microsoft's ABI passes its
 * address as a parameter: a member function's
 * (doc/CODEGEN-miscompiles.md, 2026-12-30).
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: "?second@@YAHAEBUMaker@@@Z": \tcallq\t"\?make@Maker@@QEBA\?AUNumber@@XZ"
 */
struct Number {
    int value;
    ~Number();
};
struct Maker {
    __attribute__((pure)) Number make() const;
};
int second(const Maker &a)
{
    return a.make().value;
}
