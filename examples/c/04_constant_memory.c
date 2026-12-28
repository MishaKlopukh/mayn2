/* Exercise direct and intrinsic accesses to the same word of RAM. */
int main(void) {
    int value = 37;
    poke(512, value);
    if (peek(512) != 37) { putc('E'); return 1; }
    *(int *)512 = 42;
    if (*(int *)512 != 42 || peek(512) != 42) { putc('E'); return 1; }
    poke(512, peek(512) + 1);
    if (*(int *)512 != 43) { putc('E'); return 1; }
    putc('P');
    putc('\n');
    return 0;
}
