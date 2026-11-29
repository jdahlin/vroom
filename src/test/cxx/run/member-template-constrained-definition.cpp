/* cxx-run-flags: -std=c++20 */
/* [temp.mem]/1, [temp.over.link]/7: a constrained member template defined
   outside its class matches the declaration with the equivalent
   template-head and requires-clauses */
template <class T> constexpr bool small_v = sizeof(T) <= 4;
template <class T> concept small = small_v<T>;
template <class T> concept big = (sizeof(T) > 4);

struct Object {
    template <class T>
        requires small_v<T>
    int head(T value);
    template <class T>
        requires big<T>
    int head(T value);
    template <small T> int typed(T value);
    template <big T> int typed(T value);
    template <class T>
        requires small<T>
    static int forward(Object &object, T value)
    {
        return object.head<T>(value);
    }
};

template <class T>
    requires big<T>
int Object::head(T value)
{
    return static_cast<int>(value) + 200;
}
template <class T>
    requires small_v<T>
int Object::head(T value)
{
    return static_cast<int>(value) + 100;
}
template <big T> int Object::typed(T value)
{
    return static_cast<int>(value) + 6;
}
template <small T> int Object::typed(T value)
{
    return static_cast<int>(value) + 5;
}

template <class T> struct Box {
    template <class U>
        requires small<U>
    int get(U value);
};
template <class T>
template <class U>
    requires small<U>
int Box<T>::get(U value)
{
    return static_cast<int>(value) + static_cast<int>(sizeof(T));
}

int main()
{
    Object o;
    Box<long long> box;
    if (o.head(1) != 101 || o.head(2LL) != 202)
        return 1;
    if (o.typed(1) != 6 || o.typed(2LL) != 8)
        return 2;
    if (Object::forward(o, 3) != 103)
        return 3;
    if (box.get(1) != 9)
        return 4;
    return 0;
}
