/* diag-vxx-flags: -std=c++20  */
/* [ext:clang_later_edition_features]: a label that ends a compound-statement, C++23's (P2324R2) */
void f(int k)
{
    switch (k) {
    case 1:
        return;
    default:
    }
    if (k)
        goto end;
    return;
end:
}
