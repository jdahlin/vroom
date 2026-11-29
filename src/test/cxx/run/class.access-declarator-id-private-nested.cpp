/* [class.access]/6, [class.access.nest]/1: "the names in the declarator-id of
   a member's definition outside its class are checked as in the member": a
   private nested class named in a nested-name-specifier of the definition
   (libc++'s locale::__imp) is accessible */
class outer {
    class imp {
    public:
        template <class T>
        int twice(T v);
        int plain(int v);
        static int count;
    };
    imp *state;

public:
    outer();
    int run(int v);
};

template <class T>
inline int outer::imp::twice(T v)
{
    return static_cast<int>(v) * 2;
}

int outer::imp::plain(int v)
{
    return v + 1;
}

int outer::imp::count = 3;

outer::outer() : state(new imp) {}

int outer::run(int v)
{
    return state->twice(v) + state->plain(v) + imp::count;
}

int main()
{
    outer o;
    if (o.run(5) != 19)
        return 1;
    return 0;
}
