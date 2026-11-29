// [expr.ass]/9: x = {a, b} of a class whose operator= template takes no list
// is the implicit assignment from the temporary the list initializes
// (libc++'s std::error_code = {EINVAL, generic_category()}).
struct cat { int id; };
struct ec {
    int v; const cat *c;
    ec() : v(0), c(0) {}
    ec(int a, const cat &b) : v(a), c(&b) {}
    template <class E, class = typename E::is_enum> ec &operator=(E) { return *this; }
};
const cat &gen() { static cat x = {7}; return x; }
int main() { ec e; e = {5, gen()}; return e.v == 5 && e.c->id == 7 ? 0 : 1; }
