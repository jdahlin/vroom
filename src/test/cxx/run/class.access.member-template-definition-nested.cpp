/* [class.access]/6: the out-of-class definition of a member template of a
   private nested class names it, with the member's access (V8's
   MarkingWorklists::ExternalMarkingWorklist::Push) */
extern "C" int printf(const char *, ...);

class Worklists
{
    class Inner
    {
      public:
        template <int K = 2> int Push();

      private:
        template <int K> struct Guard {
            int value = K;
        };
        int base = 40;
    };

  public:
    int run()
    {
        Inner i;
        return i.Push() + i.Push<5>();
    }
};

template <int K> int Worklists::Inner::Push()
{
    Guard<K> guard;
    return base + guard.value;
}

int main()
{
    Worklists w;
    printf("%d\n", w.run());
    return 0;
}
