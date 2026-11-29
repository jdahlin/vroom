/* [ext:gnu_attributes] no_sanitize_address, no_sanitize_memory and
   no_sanitize_thread, and disable_tail_calls (abseil's ABSL_ATTRIBUTE_NO_SANITIZE_MEMORY): no
   sanitizer runs, and the last only shows in a stack trace. */
__attribute__((no_sanitize_memory)) __attribute__((no_sanitize_thread))
__attribute__((no_sanitize_address, disable_tail_calls)) int one()
{
    return 1;
}
int main() { return one() - 1; }
