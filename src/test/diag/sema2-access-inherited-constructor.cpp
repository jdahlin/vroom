/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [namespace.udecl]/19: a constructor inherited through several classes is
   accessible where the first class's own would be; [class.protected]/1: a
   protected one through an object of the class that inherits it; clang's
   messages */
struct First {
  protected:
    First(int)
    {
    }
};

struct Second : First {
    using First::First;
};

struct Third : Second {
    using Second::Second;
};

struct Fourth : Third {
    Fourth() : Third(1)
    {
    }
    static void make()
    {
        Fourth f;
        (void)Fourth();
    }
};

void unrelated()
{
    Third t(1);
}
