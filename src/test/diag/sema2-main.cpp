/* diag-vxx-flags: -std=c++20 -fsema2 */
// sema2 (doc/PLAN-sema2.md S2-1): the smallest program, analysed whole
// by the rewritten rules: no diagnostic.
;
int main()
{
    {
        return 0;
    }
}
