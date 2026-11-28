/* a class template, its members, constructors and an out-of-line member */
template <typename T, typename I = unsigned> class owned_array
{
  public:
    owned_array() = default;
    owned_array(const owned_array &) = delete;
    ~owned_array()
    {
    }
    T &append(const T &value);
    T *elements = nullptr;
    unsigned count = 0;
};

template <typename T, typename I>
T &owned_array<T, I>::append(const T &value)
{
    return elements[count++] = value;
}

struct index_type {
    constexpr index_type() = default;
    constexpr explicit index_type(unsigned v) : value(v)
    {
    }
    index_type next() const
    {
        return index_type(value + 1);
    }
    unsigned value = 0;
};
