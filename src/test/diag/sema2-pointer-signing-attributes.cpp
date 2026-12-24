/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [impl.clang]: what libc++'s <typeinfo> writes: vcc signs no pointer, so
   they change nothing */
class [[_Clang::__ptrauth_vtable_pointer__(process_independent,
                                           no_address_discrimination,
                                           no_extra_discrimination)]] Info {
  protected:
    [[clang::no_field_protection]] const char *name;

  public:
    virtual ~Info();
};
