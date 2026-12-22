/* [temp.dep.type]/9, [temp.dep.expr]/3: in a template's definition, a member
   class defined later and a static data member array whose bound its
   definition gives are dependent */
extern "C" int printf(const char *, ...);

template <class T> struct Counted {
    struct Node;
    static const int table[];
    Node *first = nullptr;
    static int bytes()
    {
        return sizeof(table) / sizeof(int);
    }
    int sum()
    {
        Node a;
        a.value = table[1];
        return a.value + first->value;
    }
    int twice()
    {
        Node two[2];
        two[1].value = 4;
        return two[1].value + (*first).value;
    }
};
template <class T> struct Counted<T>::Node {
    T value;
};
template <class T> const int Counted<T>::table[] = {1, 2, 3};

static_assert(sizeof(Counted<int>::table) == 3 * sizeof(int));

int main()
{
    Counted<int> counted;
    Counted<int>::Node head{5};
    counted.first = &head;
    printf("%d %d %d\n", Counted<int>::bytes(), counted.sum(), counted.twice());
    return 0;
}
