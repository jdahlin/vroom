/* [ext:clang_nullability]: _Nullable after a class-key (abseil's
   AnyInvocable). */
template <class T> class __attribute__((visibility("default"))) _Nullable box;
template <class T> class _Nullable box
{
  public:
    T value;
};
struct _Nullable plain {
    int value;
};
int main()
{
    box<int> b{40};
    plain p{2};
    return b.value + p.value - 42;
}
