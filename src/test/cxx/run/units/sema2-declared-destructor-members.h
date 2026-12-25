// [temp.inst]: destroying a TZ here needs nothing of the members its
// destructor, defined in the other unit, destroys (chrono::time_zone's
// unique_ptr<_Impl> with _Impl incomplete)
template <class T> struct Del {
  void operator()(T *p) const {
    static_assert(sizeof(T) > 0, "");
    delete p;
  }
};
template <class T> struct Ptr {
  T *p = nullptr;
  Del<T> d;
  ~Ptr() {
    if (p)
      d(p);
  }
};
struct TZ {
  struct Impl;
  Ptr<Impl> impl;
  int *destroyed = nullptr;
  ~TZ();
};
template <class T> struct Destroy {
  static void at(T *p) { p->~T(); }
};
