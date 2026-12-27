/* [ext:clang] a custom discriminator is a 32-bit value */
struct [[clang::ptrauth_vtable_pointer(process_independent,
                                       no_address_discrimination,
                                       custom_discrimination,
                                       4294967296)]] A {
    virtual void f();
};
