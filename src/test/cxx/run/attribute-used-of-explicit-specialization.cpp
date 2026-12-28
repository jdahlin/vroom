/* [ext:gnu_attributes] used, constructor, destructor: an explicit
   specialization declared inline that has one is emitted though nothing
   refers to it; one without is not */
int ran;

template <class T> void at_start()
{
}
template <> inline __attribute__((constructor)) void at_start<int>()
{
    ran = 7;
}
template <class T> void at_end()
{
}
template <> inline __attribute__((destructor)) void at_end<int>()
{
    ran = 0;
}

template <class T> int kept()
{
    return 1;
}
template <> inline __attribute__((used)) int kept<int>()
{
    return 2;
}
template <> inline int kept<long>()
{
    return 3;
}

/* the template's attribute is its specializations' */
int started;
template <class T> __attribute__((constructor)) void registers()
{
}
template <> inline void registers<int>()
{
    started = 5;
}
template <class T> __attribute__((used)) int kept_all()
{
    return 1;
}
template <> inline int kept_all<int>()
{
    return 2;
}

template <class T> int value = 1;
template <> inline __attribute__((used)) int value<int> = 2;
template <> inline int value<long> = 3;
template <class T> struct Has {
    static int member;
};
template <class T> int Has<T>::member = 1;
template <> inline __attribute__((used)) int Has<int>::member = 2;

struct Holder {
    template <class T> int member()
    {
        return 1;
    }
};
template <> inline __attribute__((used)) int Holder::member<int>()
{
    return 2;
}

int main()
{
    return ran - 7 + started - 5;
}
