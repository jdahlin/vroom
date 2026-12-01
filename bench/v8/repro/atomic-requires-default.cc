template <class T> struct At {
  At() requires __is_constructible(T) = default;
  T v;
};
At<int> a;
