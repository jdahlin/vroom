/* A vector loop of a constant count: how often it runs is known, and where nothing is left over
 * there is no scalar loop behind it; the second half of an unrolled round is read and written at a
 * displacement.  (The counts were computed where the program ran, and a loop of no rounds kept.)
 *
 * TARGET: x86_64-linux-gnu
 * WITH: scale: mulps
 * WITHOUT: scale: mulss
 * NO-TEXT: scale: \tleaq\t[0-9]
 */
float samples[8000];
void scale(void)
{
	for (int i = 0; i < 8000; i++)
		samples[i] = samples[i] * 2.5f + 1.0f;
}
