/* [class.mem]/6, [basic.lookup.qual]: in the body of a member function of a
   class defined outside the class that declares it (class Invoker::Impl {
   ... }), a name qualified through the outer class, Invoker::Impl::Task,
   finds the member declared in that definition: as a declaration statement
   and as an explicit template argument (V8's GCInvoker::GCInvokerImpl::GCTask
   with std::make_unique). */
template <class T, class A> T *make(A a)
{
    return new T(a);
}

class Invoker {
  public:
    class Impl;
};

class Invoker::Impl {
  public:
    struct Task {
        int x;
        Task() : x(0) {}
        explicit Task(int v) : x(v) {}
    };
    static int run()
    {
        Invoker::Impl::Task t;
        t.x = 3;
        Invoker::Impl::Task *p = make<Invoker::Impl::Task>(4);
        int r = t.x + p->x;
        delete p;
        return r;
    }
};

int main()
{
    return Invoker::Impl::run() == 7 ? 0 : 1;
}
