/* diag-flags: -std=c++20 */
/* [dcl.constexpr]/2: constexpr and consteval together are ill-formed, on
   a constructor too */
/* diag-differs: vcc reports the specifier, clang its second keyword */
struct S {
    constexpr consteval S() {}
};
