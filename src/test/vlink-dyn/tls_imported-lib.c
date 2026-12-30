/* the shared object tls_imported.c is linked against */
__thread int imported = 5;
__thread long imported_two = 7;

int seen(void)
{
    return imported * 100 + (int)imported_two;
}
