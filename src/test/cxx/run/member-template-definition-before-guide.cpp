/* [temp.deduct.call]/3: the V&& of a member template defined outside its class
   with another parameter name stays a forwarding reference after a class
   template's guides were made (WTF::HashMap::set after Locker locker { lock }) */
template <class T> struct map {
    template <class V> int set(const T &, V &&);
    template <class V> int set(T &&, V &&);
    int size = 0;
};
template <class T> template <class U> int map<T>::set(const T &key, U &&value)
{
    size++;
    return key + value;
}
template <class T> template <class U> int map<T>::set(T &&key, U &&value)
{
    size += 10;
    return key - value;
}
template <class T> struct locker {
    locker(T &t) : held(&t) { t++; }
    ~locker() { --*held; }
    T *held;
};
int lock;

/* (map<int> is complete before the guides are made) */
int empty()
{
    map<int> m;
    return m.size;
}

int stored(int key, int value, map<int> &m)
{
    locker held{lock};
    return m.set(key, value) + lock;
}

int main()
{
    map<int> m;
    if (empty())
        return 3;
    if (stored(3, 4, m) != 8 || m.size != 1 || lock)
        return 1;
    int value = 2;
    if (m.set(5, value) != 3 || m.size != 11)
        return 2;
    return 0;
}
