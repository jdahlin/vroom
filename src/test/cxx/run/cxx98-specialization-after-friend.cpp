/* cxx-run-flags: -std=c++98 */
/* A friend's template-id is no earlier declaration of the explicit
   specialization, which has its own inline ([temp.expl.spec]/12). */
template <class T> int i(T) { return 1; }
struct A {
    friend int i<>(int);
};
template <> int i(int) { return 0; }
int main() { return i(5); }
