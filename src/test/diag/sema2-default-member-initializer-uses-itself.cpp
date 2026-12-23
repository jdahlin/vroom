/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.mem]/10: a default member initializer of a class template
   that needs itself, through an aggregate initialization of the current
   instantiation, as of a class that is no template */
template <class T> struct Aggregate {
    int n = Aggregate{}.n;
};
Aggregate<int> aggregate = {};
