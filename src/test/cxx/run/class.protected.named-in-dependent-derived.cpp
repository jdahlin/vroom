/* [temp.dep.type]/9, [class.protected]: a dependent base may derive from the
   class whose protected member a class template's member function names in its
   parameters.  Boost.Asio's channel_receive_op */
class Operation
{
  public:
    int seen = 0;
    void complete(int by) { function(this, static_cast<Action>(by)); }

  protected:
    enum Action { Destroy, Complete };
    typedef void (*Function)(Operation *, Action);
    Operation(Function f) : function(f) {}

  private:
    Function function;
};
template <class T> class Receive : public Operation
{
  protected:
    Receive(Operation::Function f) : Operation(f) {}
};
template <class T, class Handler> class Handled : public Receive<T>
{
  public:
    Handled() : Receive<T>(&Handled::done) {}
    static void done(Operation *base, Operation::Action action)
    {
        base->seen = action + 1;
    }
};

int main()
{
    Handled<int, int> handled;
    handled.complete(1);
    return handled.seen - 2;
}
