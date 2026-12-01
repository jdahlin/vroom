template <class T> struct id { using type = T; };
struct C {
  template <class T> C(T *object, bool (id<T>::type::*method)());
};
