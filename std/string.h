#ifndef MAYN_STRING_H
#define MAYN_STRING_H

static int m_strlen(const char *s) {
    int n = 0;
    while (s[n]) n++;
    return n;
}

static int m_strcmp(const char *a, const char *b) {
    int i = 0;
    while (a[i] && a[i] == b[i]) i++;
    return a[i] - b[i];
}

static int streq(const char *a, const char *b) {
    return m_strcmp(a, b) == 0;
}

static int m_strncmp(const char *a, const char *b, int n) {
    int i = 0;
    while (i < n && a[i] && a[i] == b[i]) i++;
    if (i == n) return 0;
    return a[i] - b[i];
}

static void m_strcpy(char *dst, const char *src) {
    int i = 0;
    while (src[i]) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void m_strncpy(char *dst, const char *src, int max_n) {
    int i = 0;
    while (i < max_n - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static void strcpy_lim(char *dst, const char *src, int max_n) {
    m_strncpy(dst, src, max_n);
}

static void m_memcpy_w(int *dst, int *src, int n) {
    int i;
    for (i = 0; i < n; i++) dst[i] = src[i];
}

static void m_memset_w(int *dst, int val, int n) {
    int i;
    for (i = 0; i < n; i++) dst[i] = val;
}

static int m_isdigit(int c) { return c >= '0' && c <= '9'; }
static int m_isspace(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static int m_atoi(const char *s) {
    int neg = 0, v = 0, i = 0;
    while (m_isspace(s[i])) i++;
    if (s[i] == '-') { neg = 1; i++; }
    while (m_isdigit(s[i])) { v = v * 10 + (s[i] - '0'); i++; }
    return neg ? -v : v;
}

#endif
