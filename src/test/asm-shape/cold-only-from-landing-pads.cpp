/* What only landing pads lead to stands behind the function's return, as they do.
 *
 * Why: cold-blocks read the lists of predecessors without making them, and the pass before it had left
 * none.  The cleanup that two landing pads share stayed in the way, with a jump over it.  (vir-shape
 * cannot show it: its verifier, after each pass, makes the lists.)
 *
 * TARGET: x86_64-linux-gnu
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * LEVEL: -O2
 * MATCH: _Z6sharedv: ret(.|\n)*_Unwind_Resume
 * NO-MATCH: _Z6sharedv: _Unwind_Resume(.|\n)*ret
 */
struct Object {
    explicit Object(int);
    Object(const Object &);
    ~Object();
};
int number();

void shared()
{
    Object first(1);
    Object third = ({
        Object second(2);
        for (int i = 0; i < 3; i++)
            number();
        second;
    });
}
