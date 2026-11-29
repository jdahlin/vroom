/* [temp.res]/6: in a class template's member definition, a member class only
   declared so far is a member of an unknown specialization: Segment::
   Delete(p); is an expression, not a declaration (V8's worklist.h). */
int deleted;
template <typename E>
class W {
public:
    class Segment;
    void Clear();
    Segment *top = nullptr;
};
template <typename E>
void W<E>::Clear()
{
    Segment *tmp = top;
    Segment::Delete(tmp);
    top = nullptr;
}
template <typename E>
class W<E>::Segment {
public:
    static void Delete(Segment *s)
    {
        deleted += s->value;
        delete s;
    }
    int value = 3;
};
int main()
{
    W<int> w;
    w.top = new W<int>::Segment;
    w.Clear();
    return deleted != 3;
}
