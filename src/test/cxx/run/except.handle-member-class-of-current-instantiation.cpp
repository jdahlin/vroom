//% flags -frtti -fexceptions
/* cxx-run-requires: os!=windows */
/* [temp.dep.type]/1, [except.handle]/3, [expr.typeid]/2: a handler of a member
   class of the current instantiation, and typeid of one, are of each
   instantiation's own class, as written (Boost.Contract's signal_equal) */
namespace std {
class type_info
{
  public:
    virtual ~type_info();
    bool operator==(const type_info &other) const
    {
        return name_ == other.name_;
    }

  private:
    type_info(const type_info &) = delete;
    const char *name_;
};
} // namespace std

int copies;

template <class T> struct Thrower {
    struct Signal {
        int value = 0;
        Signal() = default;
        Signal(const Signal &)
        {
            copies++;
        }
        virtual int which() const
        {
            return 4;
        }
    };
    struct Derived : Signal {
        int which() const override
        {
            return 5;
        }
    };
    enum Code { First = 1, Second };

    static int by_reference()
    {
        try {
            throw Derived();
        } catch (const Signal &caught) {
            return caught.which();
        } catch (...) {
        }
        return -1;
    }
    static int unnamed_reference()
    {
        try {
            throw Derived();
        } catch (const Signal &) {
            return 1;
        } catch (...) {
        }
        return -1;
    }
    static int by_value()
    {
        try {
            throw Derived();
        } catch (Signal caught) {
            return caught.which();
        } catch (...) {
        }
        return -1;
    }
    static int pointer_to_member()
    {
        try {
            throw & Signal::value;
        } catch (int Signal::*) {
            return 1;
        } catch (...) {
        }
        return -1;
    }
    static int enumeration()
    {
        try {
            throw Second;
        } catch (Code caught) {
            return caught;
        } catch (...) {
        }
        return -1;
    }

    static const std::type_info &of_type()
    {
        return typeid(Signal);
    }
    static const std::type_info &of_member_pointer()
    {
        return typeid(int Signal::*);
    }
    static const std::type_info &of_object(const Signal &object)
    {
        return typeid(object);
    }
};

int main()
{
    using Ints = Thrower<int>;
    if (Ints::by_reference() != 5 || copies != 0)
        return 1;
    if (Ints::unnamed_reference() != 1 || copies != 0)
        return 2;
    if (Ints::by_value() != 4 || copies != 1)
        return 3;
    if (Ints::pointer_to_member() != 1)
        return 4;
    if (Ints::enumeration() != 2)
        return 5;
    if (!(Ints::of_type() == typeid(Ints::Signal)))
        return 6;
    if (Ints::of_type() == Thrower<char>::of_type())
        return 7;
    if (!(Ints::of_member_pointer() == typeid(int Ints::Signal::*)))
        return 8;
    if (!(Ints::of_object(Ints::Derived()) == typeid(Ints::Derived)))
        return 9;
    return 0;
}
