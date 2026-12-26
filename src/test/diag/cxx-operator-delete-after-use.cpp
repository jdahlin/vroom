/* An operator delete declared after a delete-expression used the implicitly
   declared one, whose exception specification is noexcept(true)
   ([basic.stc.dynamic], [except.spec]): only a declaration without a
   noexcept-specifier differs from the one before it. */
void release(int *p)
{
    delete p;
    delete[] p;
}
void operator delete(void *) noexcept;
void operator delete(void *) noexcept {}
void operator delete[](void *);
