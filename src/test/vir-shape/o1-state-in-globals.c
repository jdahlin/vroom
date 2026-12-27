// A program that keeps its state in globals reads a global right behind the store to it, on every
// way to the read: the value goes along in a register, as clang's GVN has it, and does not wait
// for the store (Misc/richards_benchmark's schedule reads tcb at the start of each round).
// ROW: joined-loads
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: joined-loads
// COUNT: schedule: = load.8 @current: 1
// COUNT: called: = load.4u @state: 1
struct task {
    struct task *next;
    int state;
    struct task *(*run)(void);
};
struct task *current;
int state;
void work(void);

/* (once, in front of the loop: each round stores the next one) */
void schedule(void)
{
    while (current) {
        if (current->state)
            current = current->next;
        else
            current = current->run();
    }
}

/* (the call may write it: read again) */
int called(int x)
{
    if (x)
        state = 1;
    else
        work();
    return state;
}
