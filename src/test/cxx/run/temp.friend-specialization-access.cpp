// [temp.friend]/1, [class.friend]/5: friends named by a qualified-id or a
// template-id: one specialization, a const and a static member function, a
// constructor and destructor, an operator function, a member template.
struct Vault;
template <class T> int open_as(T);
namespace tools {
int peek(const Vault &);
template <class T> int scale(const Vault &, T);
int operator+(const Vault &, int);
}
struct Keeper {
    int seen = 0;
    explicit Keeper(const Vault &);
    ~Keeper();
    int look(const Vault &) const;
    int look(const Vault &);
    static int count();
    template <class T> int times(const Vault &, T);
};
struct Vault {
  private:
    int secret = 5;
    static int opened;
    typedef int hidden;
    friend int open_as<>(hidden);
    friend int tools::peek(const Vault &);
    friend int tools::scale<long>(const Vault &, long);
    friend int tools::operator+(const Vault &, int);
    friend Keeper::Keeper(const Vault &);
    friend Keeper::~Keeper();
    friend int Keeper::look(const Vault &) const;
    friend int Keeper::count();
    template <class T> friend int Keeper::times(const Vault &, T);
};
int Vault::opened = 0;
template <class T> int open_as(T by) { return Vault().secret * by; }
int tools::peek(const Vault &v) { return v.secret; }
template <class T> int tools::scale(const Vault &v, T by)
{
    return v.secret * static_cast<int>(by);
}
int tools::operator+(const Vault &v, int n) { return v.secret + n; }
Keeper::Keeper(const Vault &v) : seen(v.secret) { Vault::opened++; }
Keeper::~Keeper() { Vault::opened--; }
int Keeper::look(const Vault &v) const { return v.secret + 1; }
int Keeper::look(const Vault &) { return 0; }
int Keeper::count() { return Vault::opened; }
template <class T> int Keeper::times(const Vault &v, T by)
{
    return v.secret * static_cast<int>(by);
}

int main()
{
    Vault v;
    if (open_as(2) != 10 || tools::peek(v) != 5 || tools::scale(v, 3L) != 15)
        return 1;
    {
        Keeper keeper(v);
        const Keeper &constant = keeper;
        if (keeper.seen != 5 || Keeper::count() != 1)
            return 2;
        if (constant.look(v) != 6 || keeper.look(v) != 0)
            return 3;
        if (keeper.times(v, 2) != 10 || keeper.times(v, 4L) != 20)
            return 4;
        if (tools::operator+(v, 1) != 6)
            return 5;
    }
    return Keeper::count();
}
