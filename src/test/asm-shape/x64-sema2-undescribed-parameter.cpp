/* sema2: a definition with a parameter of a type whose passing is not
 * described yet (a union of __float128 and integers) that it does not read:
 * the object pointer and the VTT are still in rdi and rsi.
 *
 * Why: the signature ended with the object pointer, and the base object
 * constructor read its VTT from the stack.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _ZN6MiddleC2E5Mixed: movq\t\(%rsi\), %r
 * MATCH: _ZN6MiddleC1E5Mixed: _ZTV6Middle
 */
union Mixed {
    __float128 quad;
    long words[2];
};
struct Root {
    int root;
};
struct Middle : virtual Root {
    Middle(Mixed);
    int middle;
};
Middle::Middle(Mixed) : middle(4)
{
}
