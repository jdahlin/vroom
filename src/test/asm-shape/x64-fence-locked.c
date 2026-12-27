/* A sequentially consistent fence is a locked `or` of the stack, as clang's and gcc's.
 *
 * Why: it orders loads and stores as mfence does, in 20 cycles instead of 82 on Zen 5.
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: fence: \tlock orl\t\$0, -64\(%rsp\)\n
 * NO-MATCH: fence: mfence
 */
void fence(void)
{
	__atomic_thread_fence(__ATOMIC_SEQ_CST);
}
