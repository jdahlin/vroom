/* A member template's explicit specialization names its own template
   parameter T where the class's parameter is T: the default argument
   sizeof(T) of the declaration in the class is the class's. */
template <typename T> struct S {
    template <typename U> constexpr int SizeOfT(int param = sizeof(T)) const;
};

template <> template <typename T>
constexpr int S<int>::SizeOfT(int param) const
{
    return param;
}

int main()
{
    if (S<int>().SizeOfT<char>() != sizeof(int))
        return 1;
    return 0;
}
