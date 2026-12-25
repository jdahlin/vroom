/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [intro.compliance]/2.2: what no declaration starts with is an error of its
   own beside a bracket left open after it, and a '}' that closes nothing ends
   the declaration before it: the next is analysed ([impl.clang]) */
unknown, class Open {
    void member(int
};
int between = undeclared_between;
unknown
}
int after() { return undeclared_after; }
unknown() {
    int unclosed = (1;
}
int last = undeclared_last;
