// A nullability qualifier is no calling convention: a constructor has no type
// for it to qualify.
struct S {
    _Nonnull S(); /*% error */
};
