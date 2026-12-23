/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [class.protected]/1: a protected member of a dependent base named Base<T>::m
   in a member function is (*this).Base<T>::m (libc++'s list, __base::__end_) */
template <class T> class Imp {
protected:
    int end_ = 1;
    Imp() = default;
};
template <class T> class L : private Imp<T> {
    typedef Imp<T> base;
public:
    void link(T *f);
    int get() { return base::end_; }
    void put(int v) { base::end_ = v; int *p = &this->end_; *p = base::end_ + 1; }
};
template <class T> void L<T>::link(T *f) { f->next = base::end_; base::end_ = 2; base::end_ = f->next; }
struct N { int next; };
int main() { L<N> l; N n; l.link(&n); l.put(4); return l.get() != 5; }
