#pragma once
// a header's functions, analysed when they are used
struct Data {
    int n;
};
struct Map {
    int n;
};
template <class T> struct Holder {
    T *p;
    T *get() const { return p; }
};
struct Bytes {
};
template <class T = char *> inline int span(short *) { return 100; }
inline int span(Bytes *) { return 200; }
namespace core
{
inline int span(Data *d) { return d->n; }
inline int span(const Holder<Data> &d) { return span(d.get()); }
inline int span(const Map &d) { return d.n; }
struct Any {
    int n;
    Any(Data *d) : n(d->n + 50) {}
};
inline int size(const Any &a) { return a.n; }
inline int size(const Holder<Data> &d) { return size(d.get()); }
inline int size(Data *d) { return d->n; }
}
template <class T = char *> inline int size(short *) { return 300; }
