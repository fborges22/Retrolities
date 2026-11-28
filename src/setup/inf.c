/* Retrolities Setup - text helpers: INI style files, strings, numbers. */
#include <ctype.h>
#include "setup.h"

static void trim(char *s)
{
    char *p = s, *e;
    while (*p == ' ' || *p == '\t') p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    e = s + strlen(s);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
        *--e = 0;
}

/* Calls cb for every non-empty, non-comment line, with the current
 * [section] name.  Returns -1 if the file cannot be opened. */
int ini_read(const char *path, INI_CB cb, void *ctx)
{
    static char line[300];
    char sec[32];
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    sec[0] = 0;
    while (fgets(line, sizeof line, f)) {
        trim(line);
        if (!line[0] || line[0] == ';' || line[0] == '#') continue;
        if (line[0] == '[') {
            char *e = strchr(line, ']');
            if (e) *e = 0;
            strlcpy0(sec, line + 1, sizeof sec);
            continue;
        }
        cb(sec, line, ctx);
    }
    fclose(f);
    return 0;
}

int ini_kv(char *line, char **key, char **val)
{
    char *eq = strchr(line, '=');
    if (!eq) return 0;
    *eq = 0;
    *key = line;
    *val = eq + 1;
    trim(*key);
    trim(*val);
    return 1;
}

/* Splits s in place at sep; missing fields point at an empty string. */
int split(char *s, char sep, char **field, int max)
{
    static char empty[1];
    int n = 0;
    while (n < max) {
        char *e = strchr(s, sep);
        field[n++] = s;
        if (!e) break;
        *e = 0;
        s = e + 1;
    }
    {
        int i;
        for (i = 0; i < n; i++) trim(field[i]);
        for (i = n; i < max; i++) field[i] = empty;
    }
    return n;
}

int streqi(const char *a, const char *b)
{
    while (*a && toupper((u8)*a) == toupper((u8)*b)) a++, b++;
    return toupper((u8)*a) == toupper((u8)*b);
}

int strnieq(const char *a, const char *b, unsigned n)
{
    while (n && *a && toupper((u8)*a) == toupper((u8)*b)) a++, b++, n--;
    return n == 0 || toupper((u8)*a) == toupper((u8)*b);
}

const char *stristr(const char *hay, const char *needle)
{
    unsigned n = (unsigned)strlen(needle);
    for (; *hay; hay++)
        if (strnieq(hay, needle, n)) return hay;
    return NULL;
}

void strlcpy0(char *dst, const char *src, unsigned size)
{
    unsigned n = (unsigned)strlen(src);
    if (!size) return;
    if (n >= size) n = size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

void strlcat0(char *dst, const char *src, unsigned size)
{
    unsigned n = (unsigned)strlen(dst);
    if (n < size) strlcpy0(dst + n, src, size - n);
}

u32 hex32(const char *s)
{
    u32 v = 0;
    for (; *s; s++) {
        int c = toupper((u8)*s), d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else break;
        v = (v << 4) | (u32)d;
    }
    return v;
}

/* Compares dotted versions numerically ("1.10" > "1.9"). */
int vercmp(const char *a, const char *b)
{
    while (*a || *b) {
        u32 x = 0, y = 0;
        while (isdigit((u8)*a)) x = x * 10 + (u32)(*a++ - '0');
        while (isdigit((u8)*b)) y = y * 10 + (u32)(*b++ - '0');
        if (x != y) return x < y ? -1 : 1;
        if (*a != *b) {
            if (!isdigit((u8)*a) && !isdigit((u8)*b) && *a && *b)
                return (u8)*a < (u8)*b ? -1 : 1;
        }
        while (*a && !isdigit((u8)*a)) a++;
        while (*b && !isdigit((u8)*b)) b++;
    }
    return 0;
}

char *fmt_size(char *buf, u32 bytes)
{
    if (bytes < 1024UL * 1000)
        sprintf(buf, "%lu KB", (unsigned long)((bytes + 1023) / 1024));
    else {
        u32 t = (bytes / 1024 * 10 + 512) / 1024;
        sprintf(buf, "%lu.%lu MB", (unsigned long)(t / 10), (unsigned long)(t % 10));
    }
    return buf;
}

char *fmt_kb(char *buf, u32 kb)
{
    if (kb < 10240UL) return fmt_size(buf, kb * 1024);
    if (kb < 10UL * 1024 * 1024) sprintf(buf, "%lu MB", (unsigned long)(kb / 1024));
    else sprintf(buf, "%lu GB", (unsigned long)(kb / (1024UL * 1024)));
    return buf;
}

/* Word wraps src at width columns into dst ('\n' separated lines).  Spaces
 * at the start of a line of the source are kept (indentation). */
void wrap_text(const char *src, char *dst, unsigned width)
{
    unsigned col = 0;
    int bol = 1;                        /* at the start of a source line */
    while (*src) {
        const char *w = src;
        unsigned n;
        if (*src == '\n') { *dst++ = '\n'; src++; col = 0; bol = 1; continue; }
        if (*src == ' ') {
            src++;
            if ((col || bol) && col < width) { *dst++ = ' '; col++; }
            continue;
        }
        bol = 0;
        while (*w && *w != ' ' && *w != '\n') w++;
        n = (unsigned)(w - src);
        if (col && col + n > width) {
            if (dst[-1] == ' ') dst--;
            *dst++ = '\n';
            col = 0;
        }
        while (n > width) {             /* a word longer than a line */
            memcpy(dst, src, width);
            dst += width; src += width; n -= width;
            *dst++ = '\n';
        }
        memcpy(dst, src, n);
        dst += n; src += n; col += n;
    }
    *dst = 0;
}
