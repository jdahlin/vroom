/* diag-flags: -std=c++20 */
/* A deleted default constructor of an omitted base (CodeRabbit on #1208). */
struct B {
    B() = delete;
    B &operator=(const B &);
};
struct D : B {
    int x;
};
D d = {};
