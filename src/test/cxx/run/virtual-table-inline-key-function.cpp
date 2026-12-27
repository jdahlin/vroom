/* [abi:vtable], [class.dtor]/13: a class whose virtual functions are all declared without `inline` and defined with it has
   no key function in the end, but the first one defined is one until then: its virtual table is emitted, with the
   implicit virtual destructor, which destroys the members of the class's bases: a link error otherwise, though nothing
   here makes an object of it */
int count;
struct State {
    virtual ~State() { count++; }
    virtual int value() { return 1; }
    virtual int other() { return 2; }
};
template <class T> struct Owner {
    T *held;
    Owner() : held(nullptr) {}
    ~Owner() { delete held; }
    T *get() { return held; }
};
template <class T> class Manager {
  protected:
    Owner<T> owner;
};
class Part;
class Sampler : public State, public Manager<Part> {
  public:
    Sampler(int);
    int value() override;
    int other() override;
};
class Part {
  public:
    virtual ~Part() {}
    virtual int value() { return 3; }
};
inline int Sampler::value()
{
    return owner.get()->value() + State::value();
}
inline int Sampler::other()
{
    return owner.get()->value() + State::other();
}
int main()
{
    {
        State state;
        if (state.value() + state.other() != 3)
            return 1;
    }
    return count != 1;
}
