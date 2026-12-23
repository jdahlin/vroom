/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/2: a member function's signature that names a type of a member class: the specialization's, before the member class is needed complete */
template <class C> struct Interpreter {
    class Thread {
      public:
        enum class Consumed { yes, no };
        enum Plain { first, second };
        struct Inner {
            int v;
        };
        Thread(int pc, Consumed c) : pc(pc), consumed(c), plain(second), inner{3} {}
        int pc;
        Consumed consumed;
        Plain plain;
        Inner inner;
    };
    int run(Thread t)
    {
        if (!processed(t.pc, t.consumed))
            return 1;
        return !(value(t.inner) == 3 && is_second(t.plain));
    }
    bool processed(int pc, typename Thread::Consumed c)
    {
        switch (c) {
        case Thread::Consumed::yes:
            return pc == 1;
        case Thread::Consumed::no:
            return false;
        }
        return false;
    }
    int value(typename Thread::Inner i) { return i.v; }
    bool is_second(typename Thread::Plain p) { return p == Thread::second; }
};
int main()
{
    using I = Interpreter<char>;
    I i;
    return i.run(I::Thread(1, I::Thread::Consumed::yes));
}
