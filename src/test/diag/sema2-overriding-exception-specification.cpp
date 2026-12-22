/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [except.spec]/4: an overriding function's exception specification is not
   weaker than the overridden function's, in a class, a nested class and a
   class template's specialization; one defined as deleted may be (clang
   reports it too) */
struct Base {
    virtual void f() noexcept;
    virtual void g() noexcept(false);
    virtual void h() noexcept(sizeof(int) != 1);
    virtual void deleted() noexcept = delete;
    virtual ~Base();
};
struct Derived : Base {
    void f() override;
    void g() override;
    void h() noexcept(sizeof(int) == 1) override;
    void deleted() override = delete;
    ~Derived() noexcept(false);
};
struct Outer {
    struct Strong : Base {
        void f() noexcept(sizeof(Outer) != 0) override;
        void h() noexcept override;
    };
    struct Weak : Base {
        void f() noexcept(sizeof(Outer) == 0) override;
    };
};
template <class T> struct Holder : Base {
    void f() noexcept(sizeof(T) == 1) override;
};
Holder<char> strong;
Holder<int> weak;
