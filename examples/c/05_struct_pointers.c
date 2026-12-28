struct pair { int a; int b; };
int main(void) {
    struct pair v[3];
    struct pair *p = v;
    v[0].a = 11; v[1].a = 22; v[2].a = 33;
    if ((p++)->a != 11 || p->a != 22) return 1;
    if ((++p)->a != 33) return 1;
    p -= 2;
    if ((p + 2)->a != 33) return 1;
    p += 1;
    if (p->a != 22) return 1;
    if ((v + 2) - v != 2 || v - (v + 2) != -2) return 1;
    if (((struct pair *)(int)v + 2)->a != 33) return 1;
    putc('P'); putc('\n');
    return 0;
}
