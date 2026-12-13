/* diag-flags: -x c++ -fms-compatibility -Wmicrosoft-goto */
// [ext:microsoft] a goto past an initialization is -Wmicrosoft-goto under -fms-compatibility
/* diag-differs: clang adds a note at the variable's initialization, which vcc has not */
void bypasses()
{
    goto L;
    int x = 0;
L:;
}
