/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.mem]/10: a default member initializer that needs the implicit
   default constructor of its class, or itself in an unevaluated operand */
struct Plain {
    int n = Plain().n;
};
template <class T> struct Constructed {
    int n = Constructed().n;
};
Constructed<int> constructed;
template <class T> struct Defaulted {
    Defaulted() = default;
    int n = Defaulted().n;
};
Defaulted<int> defaulted;
template <class T> struct Measured {
    int n = sizeof(Measured{}.n);
};
Measured<int> measured;
template <class T> struct Unused {
    int n = sizeof(Unused().n);
};
