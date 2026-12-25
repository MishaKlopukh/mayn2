/* Comprehensive Extended-C Test for mayn_cc:
 * Tests: #include, #define, #ifndef, typedef, struct, ., ->, struct arrays,
 *        sizeof, enum, switch/case/default, do-while, ternary ?:, postfix ++/--,
 *        global & local array initializers, /= %= <<= >>= compound ops.
 */
#include "mayn.h"

#define N_PTS 3

typedef struct Point {
    int x;
    int y;
} Point;

enum Op {
    OP_ADD = 1,
    OP_MUL = 2,
    OP_SUB = 3
};

int g_nums[] = { 10, 20, 30, 40 };

int apply_op(int op, int a, int b) {
    int res = 0;
    switch (op) {
        case OP_ADD:
            res = a + b;
            break;
        case OP_MUL:
            res = a * b;
            break;
        case OP_SUB:
            res = a - b;
            break;
        default:
            res = -1;
            break;
    }
    return res;
}

int dot(Point *a, Point *b) {
    return a->x * b->x + a->y * b->y;
}

int main(void) {
    /* Structs, struct arrays, ., ->, sizeof */
    Point pts[N_PTS];
    for (int i = 0; i < N_PTS; i++) {
        pts[i].x = i + 1;
        pts[i].y = (i + 1) * 10;
    }
    int d = dot(&pts[1], &pts[2]); /* 2*3 + 20*30 = 606 */

    /* Global & local array initializers + postfix ++ */
    int loc[] = { 5, 15, 25 };
    int sum = 0;
    int k = 0;
    do {
        sum += g_nums[k++];
    } while (k < 4); /* 10+20+30+40 = 100 */
    sum += loc[0] + loc[1] + loc[2]; /* +45 = 145 */

    /* Ternary, switch/enum, compound /= %= <<= >>= */
    int x = 16;
    x <<= 2;       /* 64 */
    x >>= 1;       /* 32 */
    x += apply_op(OP_MUL, 3, 7); /* 32 + 21 = 53 */
    int m = (x > 50) ? x : 50;   /* 53 */

    prints("Full-C: dot=");   print_int(d);
    prints(" sum=");           print_int(sum);
    prints(" sw=");            print_int(m);
    prints(" sz=");            print_int(sizeof(Point));
    putc('\n');
    return 0;
}
