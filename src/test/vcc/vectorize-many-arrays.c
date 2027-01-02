/* a loop over rows of seven records (himeno's stencil in small): its store is told apart from more than eight
   loads at run time, and a float sum that is an fma is made in order.  Also where the rows do overlap. */
#include <stdio.h>
#include <string.h>

struct record {
    float *at;
    int row;
};

__attribute__((noinline)) static float step(struct record *to, const struct record *a, const struct record *b,
                                            const struct record *c, const struct record *d, int n)
{
    float sum = 0;
    for (int i = 0; i < n; i++) {
        float x = a->at[a->row + i] * b->at[i] + b->at[b->row + i] * c->at[i] + c->at[c->row + i] * d->at[i] +
                  d->at[d->row + i] * a->at[i] + a->at[2 * a->row + i] * b->at[2 * b->row + i] +
                  c->at[2 * c->row + i] * d->at[2 * d->row + i];
        sum += x * x;
        to->at[i] = x + to->at[to->row + i];
    }
    return sum;
}
/* the same, which nothing makes lanes of */
__attribute__((noinline)) static float step_alone(struct record *to, const struct record *a, const struct record *b,
                                                  const struct record *c, const struct record *d, int n)
{
    float sum = 0;
    for (volatile int i = 0; i < n; i++) {
        float x = a->at[a->row + i] * b->at[i] + b->at[b->row + i] * c->at[i] + c->at[c->row + i] * d->at[i] +
                  d->at[d->row + i] * a->at[i] + a->at[2 * a->row + i] * b->at[2 * b->row + i] +
                  c->at[2 * c->row + i] * d->at[2 * d->row + i];
        sum += x * x;
        to->at[i] = x + to->at[to->row + i];
    }
    return sum;
}

static float memory[2][1024];

int main(void)
{
    int failures = 0;
    for (int n = 0; n < 40; n++)
        for (int apart = 0; apart < 12; apart++) {
            float sum[2];
            for (int k = 0; k < 2; k++) {
                float *m = memory[k];
                for (int i = 0; i < 1024; i++)
                    m[i] = (float)(i * 37 % 64 - 32) / 64;
                struct record a = {m, 40}, b = {m + 150, 41}, c = {m + 300, 42}, d = {m + 450, 43};
                struct record to = {m + 600, 50};
                if (apart < 11)
                    to.at = m + 300 + 42 + apart - 5; /* (in c's row, near what the same round reads) */
                sum[k] = k ? step_alone(&to, &a, &b, &c, &d, n) : step(&to, &a, &b, &c, &d, n);
            }
            if (memcmp(memory[0], memory[1], sizeof memory[0]) || memcmp(&sum[0], &sum[1], sizeof sum[0])) {
                printf("%d elements, %d apart\n", n, apart - 5);
                failures++;
            }
        }
    return failures != 0;
}
