//% flags -std=c++20
/* [stmt.if]/2: outside an instantiation a discarded statement is checked.
   Both branches can see the init-statement. */
/* diag-differs: clang quotes the undeclared identifier */
int f() {
  if constexpr (int local = 1; false)
    return local + missing;
  else
    return local;
}
