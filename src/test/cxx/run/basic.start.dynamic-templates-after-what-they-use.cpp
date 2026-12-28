/* [basic.start.dynamic]/1: a template's static data members and variables are
   initialized in no order the standard gives; [impl.clang]: after those that
   their initializers use, by a function or not, and Qt relies on it */
struct Text {
    char at[64];
    int size;
    Text(const char *s) : at(), size(0)
    {
        while (*s)
            at[size++] = *s++;
    }
    ~Text()
    {
        size = 0;
    }
    Text operator+(const Text &other) const
    {
        Text sum(at);
        for (int i = 0; i < other.size; i++)
            sum.at[sum.size++] = other.at[i];
        return sum;
    }
    bool is(const char *s) const
    {
        int i = 0;
        for (; i < size; i++)
            if (s[i] != at[i])
                return false;
        return !s[i];
    }
};

template <class T> struct Name {
    static Text s;
    static const Text &get()
    {
        return s;
    }
};
template <class T> struct Table {
    static Text t;
    struct In {
        static Text u;
    };
};
template <class T> struct Chain {
    static Text c;
};
template <class T> Text Chain<T>::c = Table<T>::In::u + "!" + Table<T>::t;
template <class T> Text Table<T>::In::u = Text("<") + Table<T>::t + ">";
template <class T> Text Table<T>::t = Text("[") + Name<T>::get() + "]";
template <class T> Text Name<T>::s = Text("n");

template <class T> Text name = Text("v") + Name<T>::s;
template <class T> Text both[] = {name<T>, Chain<T>::c};

Text global = Text("g") + both<int>[1] + both<int>[0];

/* a registry that what is registered comes before */
struct Count {
    int n;
    Count() : n(1)
    {
        asm("");
    }
    ~Count()
    {
        n = 0;
    }
};
template <class T> struct Registry {
    static Count all;
    static int add(int i)
    {
        return all.n += i;
    }
};
template <class T, int I> struct Plug {
    static int id;
    Plug()
    {
        (void)id;
    }
};
template <class T, int I> int Plug<T, I>::id = Registry<T>::add(I);
template <class T> Count Registry<T>::all;

int main()
{
    Plug<long, 10> a;
    Plug<long, 100> b;
    if (!Chain<char>::c.is("<[n]>![n]"))
        return 1;
    if (!global.is("g<[n]>![n]vn"))
        return 2;
    if (Registry<long>::all.n != 111)
        return 3;
    return 0;
}
