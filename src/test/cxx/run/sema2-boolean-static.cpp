/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [conv.bool]/1 in a constant initializer: 256 is true (one byte
   holding 1), not its low byte; main's return promotes it */
bool static_true = 256;
int main()
{
    return static_true;
}
