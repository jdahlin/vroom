/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/2: a call through a pointer completes the member class, whose
   function is the specialization's */
template <class V> struct Contextual {
    struct Scope {
        V value;
        V &get() { return value; }
        V twice() const { return static_cast<V>(value + value); }
    };
    static Scope *&top()
    {
        static Scope *current = nullptr;
        return current;
    }
    static V &get() { return top()->get(); }
    static V twice(const Scope *s) { return s->twice(); }
};

int read() { return Contextual<int>::get(); }
long twice(const Contextual<long>::Scope *s)
{
    return Contextual<long>::twice(s);
}

int main()
{
    Contextual<int>::Scope s{7};
    Contextual<int>::top() = &s;
    Contextual<long>::Scope l{4};
    return read() - 7 + static_cast<int>(twice(&l)) - 8;
}
