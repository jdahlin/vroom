// [temp.explicit]/10, [temp.over.link]/6: extern template declarations of a
// function template's specializations before its definition, which names the
// template parameters differently (libc++'s __sort in <__algorithm/sort.h> and
// src/algorithm.cpp); the explicit instantiation uses the definition's names.
template <class Comp, class It> int sortit(It, It, Comp);
extern template int sortit<int, char *>(char *, char *, int);
extern template int sortit<int, int *>(int *, int *, int);

template <class Comp, class RandomAccessIterator>
int sortit(RandomAccessIterator first, RandomAccessIterator last, Comp) {
    if (first == last)
        return 0;
    return static_cast<int>(last - first);
}
template int sortit<int, char *>(char *, char *, int);
template int sortit<int, int *>(int *, int *, int);
int main() {
    char a[4];
    int b[3];
    if (sortit<int, char *>(a, a + 4, 0) != 4)
        return 1;
    if (sortit<int, int *>(b, b + 3, 0) != 3)
        return 2;
    if (sortit<int, int *>(b, b, 0) != 0)
        return 3;
    return 0;
}
