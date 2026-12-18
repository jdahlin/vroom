/* cxx-run-flags: -std=c++20 */
/* [class.access]/6, [temp.expl.spec]/5: a member function template of a
   private member class of an explicit specialization, defined outside it with
   a qualifier that has a template-id (boost cobalt's channel<void>::read_op::
   await_suspend). */
template <class P> struct handle { P p; };
template <class T> struct channel;
template <> struct channel<void> {
  private:
    struct read_op {
        template <class P> int await_suspend(handle<P> h);
    };
  public:
    int go() { read_op r; return r.await_suspend(handle<int>{3}); }
};
template <class P> int channel<void>::read_op::await_suspend(handle<P> h) { return h.p; }
int main() { channel<void> c; return c.go() == 3 ? 0 : 1; }
