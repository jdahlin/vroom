/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [class.access]/4 of a defaulted constructor or assignment
   operator, and [over.match.viable] of a defaulted operator's declared
   parameter, which the implicit implementation does not replace; on
   clang's lines and with their messages */
struct PrivateConstructor {
  private:
    PrivateConstructor() = default;

  public:
    static PrivateConstructor make()
    {
        PrivateConstructor made;
        return made;
    }
};
void construct()
{
    PrivateConstructor p;
}
struct Constructed {
  private:
    Constructed(int) {}
};
void construct_with_argument()
{
    Constructed c(1);
}
struct PrivateAssignment {
  private:
    PrivateAssignment &operator=(const PrivateAssignment &) = default;
};
void assign(PrivateAssignment &a, PrivateAssignment &b)
{
    a = b;
}
struct NonConstSource {
    NonConstSource &operator=(NonConstSource &) = default;
};
void assign_const(NonConstSource &a, const NonConstSource &b)
{
    a = b;
}
void assign_non_const(NonConstSource &a, NonConstSource &b)
{
    a = b;
}
