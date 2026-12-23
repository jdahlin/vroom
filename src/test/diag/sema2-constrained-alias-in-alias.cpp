/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a constrained alias template with a dependent argument in an alias
   template's definition is checked where that alias is used */
template<class T> concept Small = sizeof(T) <= 4;
template<Small T> using S = T;
template<class T> using O = S<T>;
O<int> right;
O<long> wrong;
