/* A loop bound that a call wrote through the local's address is read once, before the loop,
 * not from the stack on every round.
 *
 * Why: Stockfish's AffineTransformSparseInput::propagate calls find_nnz(input, nnz, &count) and
 * then runs for (j = 0; j < count; ++j); the loop writes no memory, but hoist-loop-loads left
 * loads of frame slots to promotion, which does not take a slot whose address escaped, so each
 * round compared with count on the stack.
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: sum_found: \tcmpl\t[^\n]*\(%rsp\)
 */
void find_positions(const int *input, unsigned short *out, unsigned *count);

int sum_found(const int *input)
{
	unsigned short found[64];
	unsigned count;
	int sum = 0;

	find_positions(input, found, &count);
	for (unsigned j = 0; j < count; ++j)
		sum += input[found[j]];
	return sum;
}
