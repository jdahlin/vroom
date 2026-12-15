struct B { template <class... T> static constexpr bool simple = sizeof...(T) == 1; };
template <class D, class... Args>
concept C3 = D::simple || D::template simple<Args...>;
static_assert(C3<B, int>);
int main() { return 0; }
