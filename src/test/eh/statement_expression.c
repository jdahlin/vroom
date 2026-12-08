/* Cleanup variables of statement expressions (a loop's condition and step, an initializer, one
   inside another, in functions with and without other cleanups) are run when an exception passes
   (statement_expression.cpp, built by clang++, throws and catches). */
void may_throw(void);
void note(int *p);

#define HELD(n, value) __attribute__((cleanup(note))) int n = (value)

int in_initializer(void)
{
    int x = ({
        HELD(a, 1);
        may_throw();
        a;
    });
    return x;
}

void in_loop(void)
{
    HELD(outer, 2);
    for (int i = 0; i < ({
             HELD(c, 3);
             may_throw();
             2;
         });
         i += ({
             HELD(s, 4);
             may_throw();
             1;
         }))
        may_throw();
}

void nested(void)
{
    int x = ({
        HELD(a, 5);
        int y = ({
            HELD(b, 6);
            may_throw();
            b;
        });
        may_throw();
        a + y;
    });
    HELD(after, x);
    may_throw();
}
