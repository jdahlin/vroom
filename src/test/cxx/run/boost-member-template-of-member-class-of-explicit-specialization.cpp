/* cxx-run-flags: -std=c++20 */
/* [temp.expl.spec]/5, [temp.mem]/1: a member function template of a member class of an explicit specialization is defined outside with no template<> (boost cobalt channel<void>::read_op::await_suspend). */
template <class T> struct channel;
template <> struct channel<void> {
    struct read_op {
        template <class P> int await_suspend(P p);
    };
    int go() { read_op r; return r.await_suspend(3); }
};
template <class P> int channel<void>::read_op::await_suspend(P p) { return p; }
int main() { channel<void> c; return c.go() == 3 ? 0 : 1; }
