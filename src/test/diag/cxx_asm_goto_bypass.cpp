// [ext:gnu_asm_statements] [stmt.dcl]/3: a label of asm goto is a jump's
// target, which shall not bypass an initialization
/* diag-differs: clang adds notes for the label and the variable, as for
   goto, where vcc has none */
int bypasses()
{
    asm goto("" ::::done);
    int x = 1;
done:
    return x;
}
