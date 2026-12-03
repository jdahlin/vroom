/* [basic.def.odr]/4: a reference usable in constant expressions is not
   odr-used: its name is the object it is bound to, and it has no
   definition of its own (clang emits none) */
struct cls { int id; };
extern const cls g;
static constexpr const cls &c = g;
int main() { return c.id == 7 ? 0 : 1; }
const cls g = {7};
