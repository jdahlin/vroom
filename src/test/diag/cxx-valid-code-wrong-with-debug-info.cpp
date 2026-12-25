/* diag-vxx-flags: -std=c++20 -g */
/* an error of the old analysis, which -g selects, may be of valid code */
int f() { return undeclared; }
