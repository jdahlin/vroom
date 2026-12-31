/* -fno-reorder-blocks: the blocks stay in the order of the source.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -fno-reorder-blocks
 * MATCH: guarded: call\S*\s+fail(.|\n)*call\S*\s+use
 */
int use(int *);
void fail(void);

int guarded(int *o)
{
    if (!o) {
        fail();
        return -1;
    }
    return use(o) + 1;
}
