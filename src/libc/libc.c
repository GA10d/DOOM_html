/* Minimal freestanding libc for the wasm build: heap, strings, printf,
   and a small in-memory file system that the page fills and persists. */
#include "libc.h"

WASM_IMPORT(js_print) void js_print(const char *s, int len);
WASM_IMPORT(js_save)  void js_save(const char *name, const void *data, int len);
WASM_IMPORT(js_exit)  void js_exit(int code);

int errno;

/* ------------------------------------------------------------------ heap */
typedef struct blk { size_t size; struct blk *next; int free, pad; } blk;
extern unsigned char __heap_base;
static blk *heap_head, *heap_tail;
static size_t heap_brk;

static void *sbrk_(size_t n)
{
    size_t p, end, have;
    if (!heap_brk) heap_brk = ((size_t)&__heap_base + 15) & ~(size_t)15;
    p = heap_brk; end = p + n;
    have = __builtin_wasm_memory_size(0) << 16;
    if (end > have && __builtin_wasm_memory_grow(0, (end - have + 65535) >> 16) == (size_t)-1)
        return 0;
    heap_brk = end;
    return (void *)p;
}

void *malloc(size_t n)
{
    blk *b, *r;
    n = n ? (n + 15) & ~(size_t)15 : 16;
    for (b = heap_head; b; b = b->next) {
        if (!b->free) continue;
        while (b->next && b->next->free) {          /* coalesce */
            r = b->next;
            b->size += r->size + sizeof(blk);
            b->next = r->next;
            if (heap_tail == r) heap_tail = b;
        }
        if (b->size < n) continue;
        if (b->size >= n + sizeof(blk) + 64) {      /* split */
            r = (blk *)((char *)(b + 1) + n);
            r->size = b->size - n - sizeof(blk);
            r->free = 1;
            r->next = b->next;
            b->next = r;
            if (heap_tail == b) heap_tail = r;
            b->size = n;
        }
        b->free = 0;
        return b + 1;
    }
    if (heap_tail && heap_tail->free) {             /* extend free tail */
        b = heap_tail;
        if (!sbrk_(n - b->size)) return 0;
        b->size = n; b->free = 0;
        return b + 1;
    }
    b = sbrk_(n + sizeof(blk));
    if (!b) return 0;
    b->size = n; b->free = 0; b->next = 0;
    if (heap_tail) heap_tail->next = b; else heap_head = b;
    heap_tail = b;
    return b + 1;
}

void free(void *p) { if (p) ((blk *)p - 1)->free = 1; }

void *calloc(size_t a, size_t b)
{
    void *p = malloc(a * b);
    if (p) memset(p, 0, a * b);
    return p;
}

void *realloc(void *p, size_t n)
{
    blk *b;
    void *q;
    if (!p) return malloc(n);
    b = (blk *)p - 1;
    if (b->size >= n) return p;
    if (b == heap_tail) {                           /* grow in place */
        n = (n + 15) & ~(size_t)15;
        if (!sbrk_(n - b->size)) return 0;
        b->size = n;
        return p;
    }
    q = malloc(n);
    if (q) { memcpy(q, p, b->size); free(p); }
    return q;
}

/* --------------------------------------------------------------- strings */
void *memcpy(void *d, const void *s, size_t n) { return __builtin_memcpy(d, s, n); }
void *memmove(void *d, const void *s, size_t n) { return __builtin_memmove(d, s, n); }
void *memset(void *d, int c, size_t n) { return __builtin_memset(d, c, n); }
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
size_t strlen(const char *s) { const char *p = s; while (*p) p++; return p - s; }
char *strcpy(char *d, const char *s) { char *r = d; while ((*d++ = *s++)); return r; }
char *strncpy(char *d, const char *s, size_t n)
{
    char *r = d;
    for (; n && *s; n--) *d++ = *s++;
    for (; n; n--) *d++ = 0;
    return r;
}
char *strcat(char *d, const char *s) { strcpy(d + strlen(d), s); return d; }
int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        if (!*a) break;
    }
    return 0;
}
int strcmp(const char *a, const char *b) { return strncmp(a, b, (size_t)-1); }
int libc_toupper(int c) { return c - 'a' < 26u ? c - 32 : c; }
int libc_tolower(int c) { return c - 'A' < 26u ? c + 32 : c; }
int strncasecmp(const char *a, const char *b, size_t n)
{
    int x, y;
    for (; n; n--) {
        x = libc_tolower((unsigned char)*a++);
        y = libc_tolower((unsigned char)*b++);
        if (x != y) return x - y;
        if (!x) break;
    }
    return 0;
}
int strcasecmp(const char *a, const char *b) { return strncasecmp(a, b, (size_t)-1); }
char *strchr(const char *s, int c)
{
    for (;; s++) { if (*s == (char)c) return (char *)s; if (!*s) return 0; }
}
char *strrchr(const char *s, int c)
{
    const char *r = 0;
    for (;; s++) { if (*s == (char)c) r = s; if (!*s) return (char *)r; }
}
char *strdup(const char *s)
{
    char *d = malloc(strlen(s) + 1);
    return d ? strcpy(d, s) : 0;
}
int atoi(const char *s)
{
    int v = 0, neg = 0;
    while (isspace(*s)) s++;
    if (*s == '-' || *s == '+') neg = *s++ == '-';
    while (isdigit(*s)) v = v * 10 + *s++ - '0';
    return neg ? -v : v;
}
char *libc_getenv(const char *n) { return strcmp(n, "HOME") ? 0 : "."; }

void exit(int code) { js_exit(code); __builtin_trap(); }

/* ---------------------------------------------------------------- printf */
int vsnprintf(char *out, size_t cap, const char *f, va_list ap)
{
    size_t n = 0;
    char buf[12];
#define PUT(c) do { if (n + 1 < cap) out[n] = (c); n++; } while (0)
    for (; *f; f++) {
        int left = 0, zero = 0, width = 0, prec = -1, len, neg = 0, num = 1, zeros, pad, i;
        unsigned u = 0, base = 10;
        const char *s = buf;
        if (*f != '%') { PUT(*f); continue; }
        for (f++;; f++) {
            if (*f == '-') left = 1;
            else if (*f == '0') zero = 1;
            else if (*f != '+' && *f != ' ' && *f != '#') break;
        }
        if (*f == '*') { width = va_arg(ap, int); f++; }
        else while (isdigit(*f)) width = width * 10 + *f++ - '0';
        if (*f == '.') {
            f++; prec = 0;
            if (*f == '*') { prec = va_arg(ap, int); f++; }
            else while (isdigit(*f)) prec = prec * 10 + *f++ - '0';
        }
        while (*f == 'l' || *f == 'h' || *f == 'z') f++;
        switch (*f) {
        case 'd': case 'i': { int v = va_arg(ap, int); u = v; if (v < 0) { neg = 1; u = -u; } break; }
        case 'u': u = va_arg(ap, unsigned); break;
        case 'x': case 'X': case 'p': u = va_arg(ap, unsigned); base = 16; break;
        case 'c': buf[0] = (char)va_arg(ap, int); num = 0; len = 1; break;
        case 's':
            s = va_arg(ap, const char *);
            if (!s) s = "(null)";
            for (len = 0; s[len] && (prec < 0 || len < prec); len++);
            num = 0;
            break;
        case 0: f--; /* fall through */
        default: buf[0] = *f; num = 0; len = 1; break;
        }
        if (num) {
            char *e = buf + sizeof buf;
            do { *--e = "0123456789abcdef0123456789ABCDEF"[u % base + (*f == 'X') * 16]; u /= base; } while (u);
            s = e; len = buf + sizeof buf - e;
        }
        zeros = num && prec > len ? prec - len : 0;
        pad = width - len - zeros - neg;
        if (pad < 0) pad = 0;
        if (num && zero && !left && prec < 0) { zeros += pad; pad = 0; }
        if (!left) for (i = 0; i < pad; i++) PUT(' ');
        if (neg) PUT('-');
        while (zeros-- > 0) PUT('0');
        for (i = 0; i < len; i++) PUT(s[i]);
        if (left) for (i = 0; i < pad; i++) PUT(' ');
    }
    if (cap) out[n < cap ? n : cap - 1] = 0;
#undef PUT
    return (int)n;
}
int vsprintf(char *o, const char *f, va_list ap) { return vsnprintf(o, 0x7fffffff, f, ap); }
int sprintf(char *o, const char *f, ...)
{
    va_list ap; int r;
    va_start(ap, f); r = vsprintf(o, f, ap); va_end(ap);
    return r;
}
int snprintf(char *o, size_t c, const char *f, ...)
{
    va_list ap; int r;
    va_start(ap, f); r = vsnprintf(o, c, f, ap); va_end(ap);
    return r;
}

/* ------------------------------------------------------ in-memory files */
typedef struct { char name[48]; unsigned char *data; int size, cap, dirty; } vnode;
typedef struct { vnode *v; int pos, used; } vfd;
struct FILE_s { int fd; };
#define NV 48
#define NFD 32
static vnode vn[NV];
static vfd fds[NFD];
static FILE stdfiles[2] = {{-1}, {-2}};
FILE *stdout = &stdfiles[0], *stderr = &stdfiles[1], *stdin = 0;

static const char *vnorm(const char *n)
{
    while (n[0] == '.' && (n[1] == '/' || n[1] == '\\')) n += 2;
    return n;
}
static vnode *vfind(const char *n, int create)
{
    int i;
    vnode *f = 0;
    n = vnorm(n);
    for (i = 0; i < NV; i++) {
        if (vn[i].name[0] && !strcasecmp(vn[i].name, n)) return &vn[i];
        if (!vn[i].name[0] && !f) f = &vn[i];
    }
    if (!create || !f || strlen(n) >= sizeof f->name) return 0;
    strcpy(f->name, n);
    return f;
}

/* Called by the page to hand a file (WAD, savegame, config) to the game. */
WASM_EXPORT(vfs_add) void vfs_add(const char *name, unsigned char *data, int size)
{
    vnode *v = vfind(name, 1);
    if (!v) return;
    if (v->data && v->data != data) free(v->data);
    v->data = data; v->size = v->cap = size; v->dirty = 0;
}

int open(const char *name, int flags, ...)
{
    int i;
    vnode *v = vfind(name, flags & O_CREAT);
    if (!v) return -1;
    for (i = 3; i < NFD && fds[i].used; i++);
    if (i == NFD) return -1;
    if (flags & O_TRUNC) { v->size = 0; v->dirty = 1; }
    fds[i].v = v; fds[i].pos = 0; fds[i].used = 1;
    return i;
}
static vfd *getfd(int fd) { return fd >= 3 && fd < NFD && fds[fd].used ? &fds[fd] : 0; }
int close(int fd)
{
    vfd *d = getfd(fd);
    if (!d) return -1;
    if (d->v->dirty) { d->v->dirty = 0; js_save(d->v->name, d->v->data, d->v->size); }
    d->used = 0;
    return 0;
}
int read(int fd, void *buf, unsigned n)
{
    vfd *d = getfd(fd);
    int left;
    if (!d) return -1;
    left = d->v->size - d->pos;
    if ((int)n > left) n = left > 0 ? left : 0;
    memcpy(buf, d->v->data + d->pos, n);
    d->pos += n;
    return n;
}
int write(int fd, const void *buf, unsigned n)
{
    vfd *d = getfd(fd);
    vnode *v;
    int end;
    if (!d) return -1;
    v = d->v; end = d->pos + n;
    if (end > v->cap) {
        int c = end * 2 > 4096 ? end * 2 : 4096;
        unsigned char *p = malloc(c);
        if (!p) return -1;
        if (v->data) memcpy(p, v->data, v->size);
        v->data = p; v->cap = c;               /* old block (maybe the page's) leaks */
    }
    memcpy(v->data + d->pos, buf, n);
    d->pos = end;
    if (end > v->size) v->size = end;
    v->dirty = 1;
    return n;
}
long lseek(int fd, long off, int whence)
{
    vfd *d = getfd(fd);
    if (!d) return -1;
    d->pos = off + (whence == SEEK_CUR ? d->pos : whence == SEEK_END ? d->v->size : 0);
    return d->pos;
}
int fstat(int fd, struct stat *st)
{
    vfd *d = getfd(fd);
    if (!d) return -1;
    st->st_size = d->v->size;
    return 0;
}
int stat(const char *n, struct stat *st)
{
    vnode *v = vfind(n, 0);
    if (!v) return -1;
    st->st_size = v->size;
    return 0;
}
int access(const char *n, int mode) { (void)mode; return vfind(n, 0) ? 0 : -1; }

/* stdio on top of the descriptors; stdout/stderr go to the console */
static char conbuf[256];
static int conlen;
static void conput(const char *s, int n)
{
    for (; n; n--, s++) {
        if (*s == '\n' || conlen == sizeof conbuf) { js_print(conbuf, conlen); conlen = 0; }
        if (*s != '\n') conbuf[conlen++] = *s;
    }
}
FILE *fopen(const char *n, const char *mode)
{
    FILE *f;
    int fd = open(n, mode[0] == 'r' ? O_RDONLY : O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0) return 0;
    f = malloc(sizeof *f);
    f->fd = fd;
    return f;
}
int fclose(FILE *f) { int r = close(f->fd); free(f); return r; }
size_t fread(void *b, size_t s, size_t n, FILE *f) { return s ? read(f->fd, b, s * n) / s : 0; }
size_t fwrite(const void *b, size_t s, size_t n, FILE *f)
{
    if (f->fd < 0) { conput(b, s * n); return n; }
    return s ? write(f->fd, b, s * n) / s : 0;
}
int fseek(FILE *f, long o, int w) { return lseek(f->fd, o, w) < 0 ? -1 : 0; }
long ftell(FILE *f) { return lseek(f->fd, 0, SEEK_CUR); }
int feof(FILE *f) { vfd *d = getfd(f->fd); return !d || d->pos >= d->v->size; }
int fflush(FILE *f) { (void)f; return 0; }
int vfprintf(FILE *f, const char *fmt, va_list ap)
{
    char b[1024];
    int n = vsnprintf(b, sizeof b, fmt, ap);
    if (n >= (int)sizeof b) n = sizeof b - 1;
    fwrite(b, 1, n, f);
    return n;
}
int fprintf(FILE *f, const char *fmt, ...)
{
    va_list ap; int r;
    va_start(ap, fmt); r = vfprintf(f, fmt, ap); va_end(ap);
    return r;
}
int printf(const char *fmt, ...)
{
    va_list ap; int r;
    va_start(ap, fmt); r = vfprintf(stdout, fmt, ap); va_end(ap);
    return r;
}
