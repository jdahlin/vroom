#ifndef UNIT_VALUE
#define UNIT_VALUE 0
#endif
template <class T> struct N {
    static int id;
};
template <class T> int N<T>::id = UNIT_VALUE;
