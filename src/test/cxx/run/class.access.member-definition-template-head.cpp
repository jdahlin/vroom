// [class.access]/6: the template-head of a member's definition outside its
// class names private members of the enclosing class (cppgc's
// StatsCollector::InternalScope)
class Collector
{
  private:
    enum Category { enabled, disabled };

  public:
    template <Category c> struct Scope {
        static int value();
    };
    static int use()
    {
        return Scope<disabled>::value();
    }
};

template <Collector::Category c> int Collector::Scope<c>::value()
{
    return c + 5;
}

int main()
{
    if (Collector::use() != 6)
        return 1;
    return 0;
}
