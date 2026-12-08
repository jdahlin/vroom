/* A struct copied whole and then read by one field stays in a register: the field is the copy
 * shifted and narrowed, not a load from a stack slot in the inner loop.
 *
 * Why: Stockfish's partial_insertion_sort keeps `ExtMove tmp = *p` (8 bytes) and compares
 * tmp.value (the int at byte 4) on every step of its inner loop; slot promotion only merged
 * accesses at one offset, so tmp stayed on the stack and each step loaded it again.
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: sort_by_value: \tcmpl\t[^\n]*\(%rsp\)
 */
typedef struct {
	unsigned short data;
	int value;
} Entry;

void sort_by_value(Entry *begin, Entry *end, int limit)
{
	for (Entry *sorted_end = begin, *p = begin + 1; p < end; ++p)
		if (p->value >= limit) {
			Entry tmp = *p, *q;
			*p = *++sorted_end;
			for (q = sorted_end; q != begin && (q - 1)->value < tmp.value; --q)
				*q = *(q - 1);
			*q = tmp;
		}
}
