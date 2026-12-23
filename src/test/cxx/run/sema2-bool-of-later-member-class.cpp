/* cxx-run-flags: -std=c++20 -fsema2 -w */
/* [temp.res]/8: a member class of a class template defined after the body that
   converts it to bool waits for its conversion function */
int puts_;
template <class C> struct os {
    struct sentry;
    void put()
    {
        sentry s;
        if (s)
            ++puts_;
        while (!s) {}
        if (s && s)
            puts_ += s ? 10 : 0;
    }
};
template <class C> struct os<C>::sentry {
    explicit operator bool() const { return true; }
};
int main() { os<int> o; o.put(); return puts_ != 11; }
