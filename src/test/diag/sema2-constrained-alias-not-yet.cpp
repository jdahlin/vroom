/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a constrained alias template with a dependent argument where its
   constraint would decide an answer, not analysed yet */
template<class T> concept Small = sizeof(T) <= 4;
template<Small T> using S = T;
template<class T> concept C = requires { typename S<T>; };
