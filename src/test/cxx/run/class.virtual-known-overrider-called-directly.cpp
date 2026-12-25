/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
// [impl.clang] A virtual function known to be the final overrider is called directly, at every level.  WebKit's
// destroying operator delete relies on it: the object of a final class is destroyed, then asked for its count, when its
// virtual table pointer is that of a base class whose function is pure.
extern "C" int printf(const char *, ...);
extern "C" void free(void *);
extern "C" void *malloc(__SIZE_TYPE__);

namespace std
{
struct destroying_delete_t {
    explicit destroying_delete_t() = default;
};
} // namespace std

struct Counted {
    virtual int count() const = 0;
    virtual int kind() const = 0;
    virtual ~Counted()
    {
        printf("~Counted\n");
    }
};

struct Process : Counted {
    int counted = 3;
    int count() const final
    {
        return counted;
    }
    int kind() const override
    {
        return 1;
    }
};

struct WebProcess final : Process {
    int kind() const override
    {
        return 2;
    }
    void *operator new(__SIZE_TYPE__ size)
    {
        return malloc(size);
    }
    void operator delete(WebProcess *object, std::destroying_delete_t, __SIZE_TYPE__)
    {
        object->WebProcess::~WebProcess();
        // a final function of a base class, and a function of a final class
        printf("deleted: count %d kind %d\n", object->count(), object->kind());
        free(object);
    }
};

// one with a base class's function and a derived one that has its own: still by the table, or the right one directly
struct Left {
    int left = 1;
    virtual int value()
    {
        return left;
    }
};
struct Right {
    int right = 2;
    virtual int value()
    {
        return right;
    }
    virtual int other()
    {
        return right * 10;
    }
};
struct Both : Left, Right {
    int value() override
    {
        return left + right;
    }
};
struct Last final : Both {
    int own = 7;
    int other() override
    {
        return own;
    }
};
struct Holder {
    Both member;
};

template <class T> struct Made {
    T value;
    explicit Made(T value) : value(value)
    {
    }
    virtual T get()
    {
        return value;
    }
};

struct Virtual : virtual Right {
    int right_too = 5;
};
struct Joined final : Virtual {
    int value() override
    {
        return right + right_too;
    }
};

int through(Right &right)
{
    return right.value() * 100 + right.other();
}

int main()
{
    Counted *counted = new WebProcess;
    printf("count %d kind %d\n", counted->count(), counted->kind());
    delete counted;

    Both both;
    Last last;
    Holder holder;
    Joined joined;
    Made<long> made{41};
    printf("%d %d %d\n", both.value(), both.other(), through(both));
    printf("%d %d %d\n", last.value(), last.other(), through(last));
    printf("%d %d\n", static_cast<Right &>(last).value(), static_cast<Right &>(last).other());
    printf("%d %d\n", static_cast<Left &>(both).value(), static_cast<Right &>(holder.member).value());
    printf("%d %d %d\n", holder.member.value(), holder.member.other(), Both().other());
    printf("%d %d %d\n", joined.value(), joined.other(), through(joined));
    printf("%ld %ld\n", made.get(), Made<long>{42}.get());
    return 0;
}
