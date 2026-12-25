/* diag-vxx-flags: -std=c++20 -fsema2 -ferror-limit=0 */
/* [impl.clang]: what is declared with a type that no lookup finds is analysed
   as of int, for its other errors; a variable's or parameter's name has no
   more of them. */
void parameter(unknown1 x) { missing0; x.y(); x = 3; }
void references(int *p, unknown2 &x, unknown3 &&y) { missing1; x.y(); y.z(); }
unknown4 returned() { missing2; return 1; }
unknown5 v = missing3;
unknown6 *w = missing4(1);
struct S {
    unknown7 a;
    unknown8 m() { missing5; return a; }
    void k(unknown9 q) { missing6; q(); }
    int made();
};
unknown15 S::made() { return missing12; }
void uses()
{
    unknown10 b = missing7;
    b.c();
    b + 1;
    parameter(1);
    parameter(missing8);
    references(1, 2);
    returned().z;
    v.z;
}
template <class T> void in_template(unknown11 t) { missing9; T::foo(t); }
void around(int a, const unknown12 *q, int b) { a.x; b.x; q->x; }
auto closure = [](unknown13 x) { missing10; };
typedef unknown14 Named;
void of_named(Named x) { x.y; }
void reserved(__unknown_type x) { __unknown_type y; y.z; }
void last_statement() { missing11 }
