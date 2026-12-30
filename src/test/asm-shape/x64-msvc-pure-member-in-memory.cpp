/* Microsoft's ABI: a member function returns a class at an address that is its second parameter.  A pure or
 * const one writes the object there, so its call stays where only that object is read
 * (doc/CODEGEN-miscompiles.md, 2026-12-30).
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: "?second@@YAHAEBUMaker@@@Z": \tcallq\t"\?make@Maker@@
 */
struct Plain {
    int value;
};
struct Maker {
    __attribute__((const)) Plain make(int) const;
};

int second(const Maker &maker)
{
    return maker.make(3).value;
}
