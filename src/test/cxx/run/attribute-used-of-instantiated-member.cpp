//% flags -fexceptions
/* [ext:gnu_attributes] a member function with the attribute used is defined
   and emitted with the implicit instantiation of its class, though nothing
   calls it: Boost.Serialization registers its exported classes by one, whose
   body uses a static data member with a dynamic initialization */
extern int registrations;

template <class T> struct Registration {
    static int number;
};
template <class T> int Registration<T>::number = ++registrations;

template <class Archive, class Object> struct Support {
    __attribute__((used)) static void instantiate();
    __attribute__((used)) void in_class()
    {
        (void)Registration<Object *>::number;
    }
    typedef int type;
};
template <class Archive, class Object>
void Support<Archive, Object>::instantiate()
{
    (void)Registration<Object>::number;
}

struct Archive {
};
struct Exported {
};

/* never called: overload resolution instantiates its return type */
template <class Object> void registers(Object *, int)
{
}
template <class Object>
typename Support<Archive, Object>::type registers(Object *, Archive *);

template <void (*)()> struct Named {
};
template <class T> __attribute__((used)) void named()
{
    (void)Registration<T>::number;
}
typedef Named<&named<char>> names;

int registrations = 0;

int main()
{
    registers(static_cast<Exported *>(nullptr), 0);
    return registrations != 3;
}
