/* [ext:clang] a policy is checked beside another class attribute */
struct [[deprecated, clang::ptrauth_vtable_pointer(
                         bogus_key, no_address_discrimination,
                         no_extra_discrimination)]] A {
    virtual void f();
};
