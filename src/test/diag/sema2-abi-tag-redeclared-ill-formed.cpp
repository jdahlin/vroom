/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [abi:mangle.abi-tag]: a redeclaration adds no abi_tag */
int added();
__attribute__((abi_tag("x"))) int added() { return 1; }
__attribute__((abi_tag("x"))) int other();
__attribute__((abi_tag("y"))) int other() { return 1; }
struct Class;
struct __attribute__((abi_tag("x"))) Class {};
extern int variable;
__attribute__((abi_tag("x"))) int variable;
template <class T> struct Templated;
template <class T> struct __attribute__((abi_tag("x"))) Templated {};
struct Outer {
    void member();
};
__attribute__((abi_tag("x"))) void Outer::member() {}
