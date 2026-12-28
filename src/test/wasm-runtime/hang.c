/* never ends: the launcher's time limit stops it, and the cases after it still run */
volatile int spin = 1;

int main(void)
{
    while (spin) {
    }
    return 0;
}
