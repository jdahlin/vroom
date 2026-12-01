template <class... B> constexpr bool all_v = (B::value && ...);
template <class T> struct is_s { static constexpr bool value = true; };
template <class... Args>
void call(Args... args)
  requires(all_v<is_s<Args>...>)
{}
void g() { call(1, 2); }
