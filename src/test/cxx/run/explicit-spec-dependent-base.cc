// [temp.dep]/3: unqualified lookup in an explicit specialization of a member
// function of a class template searches base classes that were dependent in
// the primary template.

template <typename T, typename U = void> struct BaseTables;

template <typename U> struct BaseTables<double, U> {
    static constexpr int arr[] = {10, 20, 30};
};

template <typename T> struct Format : BaseTables<T> {
    static constexpr int get(int i);
};

template <> inline constexpr int Format<double>::get(int i) { return arr[i]; }

int main() { return Format<double>::get(2) == 30 ? 0 : 1; }
