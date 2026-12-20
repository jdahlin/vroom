/* diag-vxx-flags: -std=c++20 -fsema2 */
// [stmt.return]/2: a return statement with no operand only in a function
// returning cv void, a constructor or a destructor.
int f()
{
    return;
}
