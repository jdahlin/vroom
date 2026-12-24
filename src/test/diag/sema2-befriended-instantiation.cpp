/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [temp.friend]/1: the access of a template that may instantiate to the
   befriended function is its instantiation's to check */
int h(int);
template <class T> int h(T);
template <class T> int k(T *);
class X {
    friend int h(int);
    int n;
};
int h(int) { return X().n; }
template <class T> int h(T) { return X().n; }
template <class T> int k(T *) { return X().n; }
template int h(int);
