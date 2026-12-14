/* Minimal freestanding libc for the wasm build of DOOM. */
#ifndef LIBC_H
#define LIBC_H
typedef __builtin_va_list va_list;
#define va_start(v, l) __builtin_va_start(v, l)
#define va_end(v)      __builtin_va_end(v)
#define va_arg(v, t)   __builtin_va_arg(v, t)
typedef __SIZE_TYPE__ size_t;
#define NULL ((void *)0)

#define WASM_IMPORT(n) __attribute__((import_module("env"), import_name(#n)))
#define WASM_EXPORT(n) __attribute__((export_name(#n), visibility("default")))

/* stdio */
typedef struct FILE_s FILE;
extern FILE *stdout, *stderr, *stdin;
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
int  printf(const char *, ...);
int  fprintf(FILE *, const char *, ...);
int  sprintf(char *, const char *, ...);
int  snprintf(char *, size_t, const char *, ...);
int  vsprintf(char *, const char *, va_list);
int  vsnprintf(char *, size_t, const char *, va_list);
int  vfprintf(FILE *, const char *, va_list);
FILE *fopen(const char *, const char *);
int  fclose(FILE *);
size_t fread(void *, size_t, size_t, FILE *);
size_t fwrite(const void *, size_t, size_t, FILE *);
int  fseek(FILE *, long, int);
long ftell(FILE *);
int  feof(FILE *);
int  fflush(FILE *);
#define setbuf(f, b) ((void)0)
#define getchar() 0
#define putchar(c) printf("%c", c)
#define puts(s) printf("%s\n", s)

/* stdlib */
void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void  free(void *);
int   atoi(const char *);
#define atol atoi
void  exit(int) __attribute__((noreturn));
#define abort() exit(1)
#define abs(x) __builtin_abs(x)
#define labs(x) __builtin_labs(x)
#define getenv(x) libc_getenv(x)
char *libc_getenv(const char *);
#define alloca __builtin_alloca

/* string */
void *memcpy(void *, const void *, size_t);
void *memmove(void *, const void *, size_t);
void *memset(void *, int, size_t);
int   memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
char *strcpy(char *, const char *);
char *strncpy(char *, const char *, size_t);
char *strcat(char *, const char *);
int   strcmp(const char *, const char *);
int   strncmp(const char *, const char *, size_t);
int   strcasecmp(const char *, const char *);
int   strncasecmp(const char *, const char *, size_t);
char *strchr(const char *, int);
char *strrchr(const char *, int);
char *strdup(const char *);

/* ctype */
#define toupper(c) libc_toupper(c)
#define tolower(c) libc_tolower(c)
int libc_toupper(int);
int libc_tolower(int);
#define isspace(c) ((c) == ' ' || ((unsigned)(c) - 9u) < 5u)
#define isdigit(c) ((unsigned)(c) - '0' < 10u)
#define isalpha(c) (((unsigned)(c) | 32) - 'a' < 26u)
#define isprint(c) ((unsigned)(c) - 32u < 95u)

/* posix file io over the in-memory file system */
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR   2
#define O_CREAT  0x40
#define O_TRUNC  0x200
#define O_BINARY 0
#define R_OK 4
#define W_OK 2
#define F_OK 0
struct stat { long st_size; };
/* function-like so p_spec.h's enum members named open/close stay intact */
#define open(...) libc_open(__VA_ARGS__)
#define close(fd) libc_close(fd)
int  libc_open(const char *, int, ...);
int  libc_close(int);
int  read(int, void *, unsigned);
int  write(int, const void *, unsigned);
long lseek(int, long, int);
int  fstat(int, struct stat *);
int  stat(const char *, struct stat *);
int  access(const char *, int);
#define mkdir(p, m) 0
#define unlink(p) 0
#define usleep(x) ((void)0)

extern int errno;
#endif
