/* [class.access]/6, [class.nest]/3: a nested class and a member function of
   a private member class of an explicit specialization, defined outside it
   by a qualifier with a template-id (boost cobalt's channel<void>::read_op
   ::cancel_impl). */
template <class T> struct channel;
template <> struct channel<void> {
  private:
    struct read_op {
        struct cancel_impl;
        int run();
    };
  public:
    int go() { return read_op().run(); }
};
struct channel<void>::read_op::cancel_impl { int x; };
int channel<void>::read_op::run()
{
    cancel_impl c = {3};
    return c.x;
}
int main() { channel<void> c; return c.go() == 3 ? 0 : 1; }
