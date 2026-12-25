/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.oper], [over.match.oper]: operator functions ill-formed, and
   operators no candidate or no single best candidate implements */

struct Vec {
    int x;
    Vec operator/(Vec, Vec);
    static Vec operator-(Vec);
    Vec operator~(int);
    Vec operator+(const Vec &o);
};
int operator%(int, int);
Vec operator=(Vec &, int);
Vec operator!(Vec, Vec);
Vec operator*(Vec, Vec, Vec);

struct Plain {
    int x;
};
int sum(Plain a, Plain b) { return a + b; }
int negate(Plain a) { return -a; }
int deref(Plain a) { return *a; }

/* a const object, a member that is not const */
int add(const Vec a, Vec b) { return (a + b).x; }

struct Amount {
    int x;
};
int operator*(Amount, long);
int operator*(Amount, unsigned);
int scale(Amount a) { return a * 1; }
