/* [ext:clang] a ptrauth_vtable_pointer policy with a comma and no argument
   after it has an empty argument */
struct [[clang::ptrauth_vtable_pointer(no_authentication,
                                       no_address_discrimination,
                                       no_extra_discrimination, )]] A {
    virtual void f();
};
