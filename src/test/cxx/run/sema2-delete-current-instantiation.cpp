/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/4: delete of an object of the class template's own type, in a member of it, uses the destructor and the operator delete of the class instantiated */
int total;
int released;
template <class R> struct Record {
    int n;
    explicit Record(int n) : n(n)
    {
    }
    ~Record()
    {
        total += n;
    }
    static void release(void *p)
    {
        delete static_cast<Record *>(p);
    }
    void release()
    {
        delete this;
    }
    static Record *make(int n)
    {
        return new Record(n);
    }
};
template <class T> struct List {
    struct Node {
        T value;
        Node *next;
        ~Node()
        {
            total += value;
        }
        static void operator delete(void *p)
        {
            released++;
            ::operator delete(p);
        }
    };
    Node *first = nullptr;
    void push(T value)
    {
        first = new Node{value, first};
    }
    void clear()
    {
        while (first) {
            Node *next = first->next;
            delete first;
            first = next;
        }
    }
    static void array()
    {
        Node *nodes = ::new Node[2]{{3, nullptr}, {4, nullptr}};
        ::delete[] nodes;
    }
};
int main()
{
    Record<int>::release(Record<int>::make(1));
    Record<long>::make(20)->release();
    List<int> list;
    list.push(300);
    list.push(4000);
    list.clear();
    List<long>::array();
    return !(total == 4328 && released == 2);
}
