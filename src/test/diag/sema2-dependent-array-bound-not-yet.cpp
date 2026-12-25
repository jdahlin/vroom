/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [abi:expressions]: a dependent array bound the mangler has no
   production for yet is refused where the function template is declared */
template <class T> int f(int (*p)[sizeof(T)]) { return 1; }
