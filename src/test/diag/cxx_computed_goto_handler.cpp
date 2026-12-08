/* [ext:gnu_labels_as_values] a computed goto may not leave a handler or a
   try block: nothing would end the caught exception.  One that stays in its
   handler is accepted. */
/* diag-differs: clang adds notes for the target and the block left */
void may_throw();

void out_of_handler()
{
    void *t = &&out;
    try {
        may_throw();
    } catch (...) {
        goto *t;
    }
out:;
}

void out_of_try()
{
    void *t = &&out;
    try {
        goto *t;
    } catch (...) {
    }
out:;
}

void within_handler()
{
    try {
        may_throw();
    } catch (...) {
        void *t = &&in;
        goto *t;
    in:;
    }
}
