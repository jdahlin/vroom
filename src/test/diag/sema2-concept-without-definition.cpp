/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.concept]/1: a concept without its constraint-expression constrains
   nothing; one whose head is in error is not declared */
template <class T> concept Empty;
template <Empty> struct A;
template <Empty T> struct A<T>;
template <class... T, class U> concept Packs = true;
template <class T> requires Packs<T>
what follows is not read;
int after = 1;
