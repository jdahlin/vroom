// a function parameter pack before the last parameter takes the explicit
// template arguments whole ([temp.arg.explicit]/9): the last parameter deduces
template <typename... T, typename U> int count(T..., U u) { return static_cast<int>(sizeof...(T)) * 10 + u; }
int main() {
    int r = count<float, double>(1.0f, 2.0, 3);
    r += count<float>(1.0f, 4);
    r += count<>(5);
    return r == 23 + 14 + 5 ? 0 : 1;
}
