/* cxx-run-flags: -std=c++20 */
/* [temp.expl.spec], [basic.start.dynamic]: an explicit specialization declared
   inline is a variable, not an instantiation: its initialization and its
   destruction run though nothing names it.  Programs register things so */
int made;
static int next()
{
    return ++made;
}
struct Registers {
    Registers()
    {
        made += 10;
    }
};
template <class T> int number = 0;
template <> inline int number<int> = next();
template <class T> Registers object;
template <> inline Registers object<int>{};
template <class T> struct Holder {
    static int member;
};
template <class T> int Holder<T>::member = 0;
template <> inline int Holder<int>::member = next();
/* (an implicit instantiation nothing uses is not made) */
template <class T> int unused = next();

int main()
{
    return made - 12;
}
