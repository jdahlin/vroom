/*% skip why=expects an error, checked against the words of tcc */
void defined_const(int *pointer);

void defined_const(int *const pointer)
{
    pointer = 0;
}

int main(void)
{
    return 0;
}
