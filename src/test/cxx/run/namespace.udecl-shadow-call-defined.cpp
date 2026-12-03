// [namespace.udecl]/1, [temp.mem]: a using-declaration brings a base's Reset()
// into a class template that declares member templates of the same name;
// vcc keeps a class copy of the base function (using_shadow_of) for that
// overload set.  A call that chose the copy named it in the tree: a symbol
// nothing defined, address 0 at run time (V8's TracedReference<T>::Reset()
// from V8Console::clearInspector: d8 crashed with the inspector on).  The
// tree names the base's function now.
static int resets;
struct traced_base {
    inline __attribute__((always_inline)) void Reset();
    int *slot = nullptr;
};
template <class T> struct basic_traced : traced_base {
    int get() const { return slot ? *slot : 0; }
};
template <class T> struct traced : basic_traced<T> {
    using basic_traced<T>::Reset;
    template <class S> inline void Reset(int *isolate, S *s);
    template <class S> inline void Reset(int *isolate, S *s, int mode);
};
void traced_base::Reset()
{
    if (!slot)
        return;
    resets++;
    slot = nullptr;
}
template <class T> template <class S> void traced<T>::Reset(int *, S *s)
{
    this->Reset();
    this->slot = s;
}
template <class T>
template <class S>
void traced<T>::Reset(int *, S *s, int)
{
    this->Reset();
    this->slot = s;
}
struct console {
    traced<int> task;
    void clear() { task.Reset(); }
};
int main()
{
    int v = 7;
    console c;
    c.task.Reset(nullptr, &v);
    if (c.task.get() != 7)
        return 1;
    c.clear();
    c.task.Reset(nullptr, &v, 1);
    c.clear();
    return resets != 2 || c.task.get() != 0;
}
