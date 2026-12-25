/* the shared object tls_imported.x86_64.c is linked against */
__thread int imported = 5;
__thread long imported_two = 7;

int seen(void)
{
    return imported * 100 + (int)imported_two;
}
