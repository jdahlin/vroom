/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [over.best.ics]/4: a list in a list is no user-defined conversion to the
   class whose copy constructor would take it */

struct Converting {
    Converting(int);
    Converting(const Converting &);
};
Converting two{{1}};
Converting three{{{1}}};

struct Default {
    Default();
    Default(const Default &);
};
Default empty{{}};

struct Polymorphic {
    virtual void f();
};
Polymorphic implicit{{}};

struct Pair {
    Pair(int, int);
    Pair(Pair &&);
};
Pair nested{{1, 2}};
Pair parenthesized({1, 2});
