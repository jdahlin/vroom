/* zlib 1.4's inflate_fast (inffast.c), reduced: the loop has more values live on each round
 * than registers (hold, bits, in, out, last, end, the two code tables and masks, the window
 * fields) and leaves through error paths that use only `strm` and `state`.  The allocator
 * entered the loop with every value in its register that the loop uses anywhere, so values
 * used in one branch only (the window copy, the second-level tables, the exits) held registers
 * and the values every round needs, here the byte just loaded in the refill (`bits < 15`),
 * went to a slot: stored from rcx, loaded back for the shift.  At the loop's header a value
 * with no use in a block that runs on every round (one that dominates the back edges, and
 * reaches the head: an exit does not) now goes to its slot when the body has more values
 * live than the target has registers (vir/register-allocation.cpp, alloc_loop_depths,
 * alloc_loop_uses, alloc_block_enter).
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: inflate_fast: movq\t%rcx, \d+\(%rsp\)\n(?:[^\n]*\n){0,3}?[^\n]*shlq\t%cl
 */
typedef struct { unsigned char op, bits; unsigned short val; } code;
typedef struct {
    const unsigned char *next_in; unsigned avail_in; unsigned char *next_out; unsigned avail_out;
    const char *msg; void *state;
} strm_t;
typedef struct {
    int mode, sane;
    unsigned wsize, whave, wnext;
    unsigned char *window;
    unsigned long hold; unsigned bits;
    const code *lencode, *distcode;
    unsigned lenbits, distbits;
} state_t;

void inflate_fast(strm_t *strm, unsigned start)
{
    state_t *state = strm->state;
    const unsigned char *in = strm->next_in;
    const unsigned char *last = in + (strm->avail_in - 5);
    unsigned char *out = strm->next_out;
    unsigned char *beg = out - (start - strm->avail_out);
    unsigned char *end = out + (strm->avail_out - 257);
    unsigned wsize = state->wsize, whave = state->whave, wnext = state->wnext;
    unsigned char *window = state->window;
    unsigned long hold = state->hold;
    unsigned bits = state->bits;
    const code *lcode = state->lencode, *dcode = state->distcode;
    unsigned lmask = (1U << state->lenbits) - 1, dmask = (1U << state->distbits) - 1;
    const code *here;
    unsigned op, len, dist;
    const unsigned char *from;

    do {
        if (bits < 15) {
            hold += (unsigned long)(*in++) << bits;
            bits += 8;
            hold += (unsigned long)(*in++) << bits;
            bits += 8;
        }
        here = lcode + (hold & lmask);
      dolen:
        op = here->bits;
        hold >>= op;
        bits -= op;
        op = here->op;
        if (op == 0) {
            *out++ = (unsigned char)(here->val);
        } else if (op & 16) {
            len = here->val;
            op &= 15;
            if (op) {
                if (bits < op) {
                    hold += (unsigned long)(*in++) << bits;
                    bits += 8;
                }
                len += (unsigned)hold & ((1U << op) - 1);
                hold >>= op;
                bits -= op;
            }
            if (bits < 15) {
                hold += (unsigned long)(*in++) << bits;
                bits += 8;
                hold += (unsigned long)(*in++) << bits;
                bits += 8;
            }
            here = dcode + (hold & dmask);
          dodist:
            op = here->bits;
            hold >>= op;
            bits -= op;
            op = here->op;
            if (op & 16) {
                dist = here->val;
                op &= 15;
                if (bits < op) {
                    hold += (unsigned long)(*in++) << bits;
                    bits += 8;
                    if (bits < op) {
                        hold += (unsigned long)(*in++) << bits;
                        bits += 8;
                    }
                }
                dist += (unsigned)hold & ((1U << op) - 1);
                hold >>= op;
                bits -= op;
                op = (unsigned)(out - beg);
                if (dist > op) {
                    op = dist - op;
                    if (op > whave) {
                        if (state->sane) {
                            strm->msg = "invalid distance too far back";
                            state->mode = 29;
                            break;
                        }
                    }
                    from = window;
                    if (wnext == 0) {
                        from += wsize - op;
                        if (op < len) {
                            len -= op;
                            do { *out++ = *from++; } while (--op);
                            from = out - dist;
                        }
                    } else {
                        from += wnext - op;
                        if (op < len) {
                            len -= op;
                            do { *out++ = *from++; } while (--op);
                            from = out - dist;
                        }
                    }
                    while (len > 2) {
                        *out++ = *from++;
                        *out++ = *from++;
                        *out++ = *from++;
                        len -= 3;
                    }
                    if (len) {
                        *out++ = *from++;
                        if (len > 1)
                            *out++ = *from++;
                    }
                } else {
                    from = out - dist;
                    do {
                        *out++ = *from++;
                        *out++ = *from++;
                        *out++ = *from++;
                        len -= 3;
                    } while (len > 2);
                    if (len) {
                        *out++ = *from++;
                        if (len > 1)
                            *out++ = *from++;
                    }
                }
            } else if ((op & 64) == 0) {
                here = dcode + here->val + (hold & ((1U << op) - 1));
                goto dodist;
            } else {
                strm->msg = "invalid distance code";
                state->mode = 29;
                break;
            }
        } else if ((op & 64) == 0) {
            here = lcode + here->val + (hold & ((1U << op) - 1));
            goto dolen;
        } else if (op & 32) {
            state->mode = 11;
            break;
        } else {
            strm->msg = "invalid literal/length code";
            state->mode = 29;
            break;
        }
    } while (in < last && out < end);

    len = bits >> 3;
    in -= len;
    bits -= len << 3;
    hold &= (1U << bits) - 1;
    strm->next_in = in;
    strm->next_out = out;
    strm->avail_in = (unsigned)(in < last ? 5 + (last - in) : 5 - (in - last));
    strm->avail_out = (unsigned)(out < end ? 257 + (end - out) : 257 - (out - end));
    state->hold = hold;
    state->bits = bits;
}
