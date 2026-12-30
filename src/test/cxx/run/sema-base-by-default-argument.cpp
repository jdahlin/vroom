// [temp.names]/3: `named<S>` begins a template-id where `named` is a member
// template of a base class that is a default template argument.
struct Stored {
    int value() const { return 6; }
};
class Type {
  public:
    template <class S, class B = Type> class Typed : public B {
      public:
        using Base = Typed<S, B>;
        using Storage = S;
        using B::B;
    };
    Type(const void *held = nullptr) : held(held) {}

  protected:
    template <class T> const T *as() const
    {
        return static_cast<const T *>(held);
    }

  private:
    const void *held;
};
class Named : public Type::Typed<Stored> {
  public:
    using Base::Base;
    int get() const;
    int inside() const { return as<Storage>()->value(); }
};
int Named::get() const
{
    int value = as<Storage>()->value();
    return value;
}

int main()
{
    Stored stored;
    Named named(&stored);
    return named.get() + named.inside() != 12;
}
