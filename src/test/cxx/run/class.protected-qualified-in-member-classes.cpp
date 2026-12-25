/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.protected]/1: a protected member named B::m through this, B and the class both members of a class
// template
extern "C" int printf(const char *, ...);
template <class R> struct Promise {
    struct Base {
        virtual void stop() { printf("base %d\n", id); }
        virtual ~Base() {}
    protected:
        Base(int i) : id(i) {}
        const int id;
    };
    template <bool C, class P> struct Then : Base {
        Then(int i) : Base(i) {}
        void stop() override { printf("then %d\n", Base::id); Base::stop(); }
    };
    void go() { Then<true, R> t(6); Base &b = t; b.stop(); }
};
int main() { Promise<int>().go(); }
