/* cxx-run-vflags: -fvir-cxx=only */
/* [basic.def.odr]/4: in the direct VIR builder, the name of a reference
   usable in constant expressions is the object it is bound to */
struct S {
    int id, other;
};
extern const S g;
static constexpr const S &whole = g;
int cell = 5;
constexpr int &writable = cell;
int main()
{
    writable += 1;
    return whole.id != 7 || whole.other != 8 || cell != 6;
}
const S g = {7, 8};
