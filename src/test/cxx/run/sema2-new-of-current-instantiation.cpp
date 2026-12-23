/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.dep.type]/1: a member class of a class template allocated in it with arguments: its constructor and allocation function are the specialization's */
template <class T> struct Atomic {
    T v;
    explicit Atomic(T t) : v(t) {}
};
template <class R> class Queue {
    struct Node;
    Node *head;

  public:
    Queue();
    ~Queue();
    int push(R r);
    struct Sized {
        static inline int allocated = 0;
        R r;
        int more;
        explicit Sized(int i) : r(), more(i) {}
        void *operator new(__SIZE_TYPE__ n)
        {
            allocated += static_cast<int>(n);
            return ::operator new(n);
        }
    };
    int sized()
    {
        Sized *s = new Sized(4), *t = new Sized{5};
        int sum = s->more + t->more;
        delete s;
        delete t;
        return sum;
    }
};
template <class R> struct Queue<R>::Node {
    Node() : next(nullptr) {}
    explicit Node(R r) : value(r), next(nullptr) {}
    R value;
    Atomic<Node *> next;
};
template <class R> Queue<R>::Queue() { head = new Node(); }
template <class R> Queue<R>::~Queue()
{
    while (head) {
        Node *n = head;
        head = n->next.v;
        delete n;
    }
}
template <class R> int Queue<R>::push(R r)
{
    Node *n = new Node(r);
    n->next.v = head;
    head = n;
    return static_cast<int>(head->value) + (head->next.v->next.v == nullptr);
}
int main()
{
    Queue<long> q;
    return !(q.push(6) == 7 && q.sized() == 9 && Queue<long>::Sized::allocated == 2 * sizeof(Queue<long>::Sized));
}
