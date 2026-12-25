/* MAYN-CC End-to-End C Suite: recursion, pointers, arrays, div/mod, loops, strings */

int g_seed = 42;
int g_arr[6];

void prints(int *s) {
    while (*s) {
        putc(*s);
        s = s + 1;
    }
}

void print_int(int n) {
    int buf[16];
    int i = 0;
    if (n == 0) {
        putc('0');
        return;
    }
    if (n < 0) {
        putc('-');
        n = -n;
    }
    while (n > 0) {
        buf[i] = (n % 10) + '0';
        n = n / 10;
        i += 1;
    }
    while (i > 0) {
        i -= 1;
        putc(buf[i]);
    }
}

int fib(int n) {
    if (n <= 1) return n;
    return fib(n - 1) + fib(n - 2);
}

void sort(int *a, int n) {
    for (int i = 0; i < n; i += 1) {
        for (int j = i + 1; j < n; j += 1) {
            if (a[j] < a[i]) {
                int t = a[i];
                a[i] = a[j];
                a[j] = t;
            }
        }
    }
}

int main() {
    prints("MAYN-CC: fib(12)=");
    print_int(fib(12));

    prints(" div=");
    print_int(-1000 / 23);
    prints(" mod=");
    print_int(-1000 % 23);

    g_arr[0] = 50; g_arr[1] = 10; g_arr[2] = 40;
    g_arr[3] = 20; g_arr[4] = 60; g_arr[5] = 30;
    sort(g_arr, 6);

    prints(" sorted=");
    for (int i = 0; i < 6; i += 1) {
        print_int(g_arr[i]);
        if (i < 5) putc(',');
    }

    int sum = 0;
    for (int k = 1; k <= 10; k += 1) {
        if (k == 5) continue;
        if (k == 9) break;
        sum += k;
    }
    prints(" sum=");
    print_int(sum + g_seed);
    putc('\n');
    return 0;
}
