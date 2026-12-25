/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.class], [temp.inst]/2: specializations of a template declared
   only are incomplete types; one defined later is instantiated where it
   is needed complete */
template<class T> struct Later;
template<class T> class Never;
struct H { Later<int> *p; Never<int> *q; };
int take(Never<char> *n) { return n == nullptr; }
template<class T> struct Later { T v; };
int main() {
    Later<int> l;
    l.v = 7;
    H h;
    h.p = &l;
    return h.p->v == 7 && take(nullptr) ? 0 : 1;
}
