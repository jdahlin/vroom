/* diag-vxx-flags: -ferror-limit=0 -std=c++20  */
/* [class.local]: what a local class may not name of its function, and the
   members it may not have */
void use(int);
void prior();

int variables(int parameter)
{
    int plain = 1;
    const int unknown = parameter;
    const int constant = 2;
    constexpr int array[2] = {1, 2};
    static int kept;
    struct Inner {
        int member = plain;
        const int &bound = constant;
        int defaulted(int n = plain) { return n; }
        int values(int i)
        {
            use(constant);
            use(array[i]);
            use(kept);
            use(sizeof(plain));
            return parameter;
        }
        int uses()
        {
            use(unknown);
            use(*(array + 1));
            constant;
            const int *address = &constant;
            return *address;
        }
        struct Deeper {
            int get() { return plain; }
        };
    };
    return 0;
}

template <class T> int in_template(T)
{
    const T constant = 1;
    struct Inner {
        int get() { return constant; }
    };
    return Inner().get();
}
int instances = in_template(1) + in_template(1.0);

struct Outer {
    int member;
    int function()
    {
        struct Inner {
            int get() { return member; }
        };
        return Inner().get();
    }
};

void members()
{
    void nearby();
    struct Named {
        static int object;
        template <class T> void function(T);
        friend void nearby();
        friend void prior();
        friend void defined() {}
        struct Nested {
            static const int object = 1;
        };
    };
    class Classy {
        static int object;
    };
    struct {
        static int object;
    } unnamed;
}

struct Elsewhere {
    struct Nested;
};
void nested()
{
    struct Here {
        struct Nested;
    };
    struct Elsewhere::Nested {
    };
    {
        struct Here::Nested {
        };
    }
}
