// THROWAWAY: the whole process as an image at the end of the -include files.
// VCC_IMAGE=FILE: written when it is not there, else mapped and gone on from.
// Needs setarch -R (libc where it was) and VXX_NOPREFETCH=1 (no threads).
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>
#include <elf.h>
#include <link.h>
#pragma clang diagnostic ignored "-Weverything"
extern "C" {
void *__libc_malloc(size_t); void *__libc_calloc(size_t, size_t); void *__libc_realloc(void *, size_t); void __libc_free(void *); void *__libc_memalign(size_t, size_t);
extern char __data_start, _end;
}
#include "port/stack-guard.h"
namespace port { extern void *(*hack_reserve)(size_t); }
namespace {
constexpr uintptr_t Base = 0x200000000000, HeapSize = uintptr_t{64} << 30, End = Base + (uintptr_t{2} << 40);
constexpr size_t Page = 4096;
bool on;
struct Header { uint64_t magic; uintptr_t bump, areas; void *lists[64][4]; uint32_t count; struct { uintptr_t at; size_t size; } area[512]; ucontext_t resume, back; char *data, *tls; size_t data_n, tls_n; bool loaded; };
Header &h() { return *reinterpret_cast<Header *>(Base); }
size_t up(size_t n, size_t to) { return (n + to - 1) & ~(to - 1); }
// four classes for each power of two
size_t block(size_t n, unsigned &c, unsigned &s) { if (n <= 64) { c = 0; s = n ? unsigned((n - 1) / 16) : 0; return (s + 1) * size_t{16}; } unsigned b = 63 - __builtin_clzll(n - 1); size_t step = size_t{1} << (b - 2); size_t r = up(n, step); s = unsigned((r - (size_t{1} << b)) / step) - 1; c = b; return r; }
void *take(size_t n) { unsigned c, s; size_t r = block(n, c, s); if (void *p = h().lists[c][s]) { h().lists[c][s] = *(void **)p; return p; }
  uintptr_t at = h().bump; if (at + 16 + r > Base + HeapSize) return nullptr; h().bump = at + 16 + r; *(size_t *)at = r; return (void *)(at + 16); }
bool in(void *p) { return uintptr_t(p) - Base < End - Base; }
size_t have(void *p) { return ((size_t *)p)[-2]; }
void *reserve(size_t n) { n = up(n, Page); uintptr_t at = up(h().areas, size_t{2} << 20); void *p = mmap((void *)at, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0); if (p == MAP_FAILED) return nullptr; h().areas = at + n + Page; if (h().count == 512) abort(); h().area[h().count++] = {at, n}; return p; }
char *tls_at(size_t &n) { auto *ph = (const ElfW(Phdr) *)getauxval(AT_PHDR); for (auto *e = ph + getauxval(AT_PHNUM); ph < e; ph++) if (ph->p_type == PT_TLS) { n = ph->p_memsz; return (char *)__builtin_thread_pointer() - up(ph->p_memsz, ph->p_align); } n = 0; return nullptr; }
struct Extent { uintptr_t at; size_t size; };
void write_all(int fd, const void *p, size_t n) { auto *c = (const char *)p; while (n) { ssize_t k = write(fd, c, n > (1u << 30) ? 1u << 30 : n); if (k <= 0) _exit(97); c += k; n -= size_t(k); } }
char *data0, *tls0;
void changed(const char *w, const char *a, const char *b, size_t n) { for (size_t i = 0; i + 8 <= n; i += 8) if (memcmp(a + i, b + i, 8)) dprintf(2, "CH %s %lx %lx\n", w, w[0] == 'd' ? (unsigned long)(b + i) : (unsigned long)i, *(unsigned long *)(b + i)); }
void save(const char *path) {
  if (getenv("VCC_IMAGE_MAPS")) { size_t n; char *t = tls_at(n); changed("data", data0, &__data_start, size_t(&_end - &__data_start)); changed("tls", tls0, t, n); }
  size_t tn; char *t = tls_at(tn); h().data_n = size_t(&_end - &__data_start); h().tls_n = tn; h().data = (char *)take(h().data_n); h().tls = (char *)take(tn + 1);
  memcpy(h().data, &__data_start, h().data_n); memcpy(h().tls, t, tn);
  static Extent ex[60000]; unsigned n = 0; static uint64_t map[1 << 16];
  int pm = open("/proc/self/pagemap", O_RDONLY);
  auto scan = [&](uintptr_t at, size_t size) { for (uintptr_t a = at; a < at + size;) { size_t k = (at + size - a) / Page; if (k > 1 << 16) k = 1 << 16; ssize_t got = pread(pm, map, k * 8, off_t(a / Page * 8)); if (got <= 0) _exit(98); k = size_t(got) / 8; for (size_t i = 0; i < k; i++) if (map[i] >> 62) { uintptr_t pg = a + i * Page; static const char zero[Page] = {}; if (!memcmp((void *)pg, zero, Page)) continue; if (n && ex[n - 1].at + ex[n - 1].size == pg) ex[n - 1].size += Page; else { if (n == 60000) _exit(96); ex[n++] = {pg, Page}; } } a += k * Page; } };
  scan(Base, up(h().bump - Base, Page)); for (uint32_t i = 0; i < h().count; i++) scan(h().area[i].at, h().area[i].size);
  int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0644); size_t head = up(16 + sizeof(Extent) * n, Page), total = 0; uint64_t first[2] = {n, head}; write_all(fd, first, 16); write_all(fd, ex, sizeof(Extent) * n); if (ftruncate(fd, off_t(head))) _exit(95); lseek(fd, off_t(head), SEEK_SET);
  for (unsigned i = 0; i < n; i++) { write_all(fd, (void *)ex[i].at, ex[i].size); total += ex[i].size; }
  close(fd); close(pm); dprintf(2, "image: %u extents, %.1f MB, heap %.1f MB, %u areas\n", n, total / 1e6, (h().bump - Base) / 1e6, h().count);
  if (getenv("VCC_IMAGE_MAPS")) { int m = open("/proc/self/maps", O_RDONLY); char b[8192]; ssize_t k; while ((k = read(m, b, 8192)) > 0) write(2, b, size_t(k)); }
}
bool load(const char *path) {
  int fd = open(path, O_RDONLY); if (fd < 0) return false; uint64_t first[2]; if (pread(fd, first, 16, 0) != 16) return false;
  auto *m = (const char *)mmap(nullptr, first[1], PROT_READ, MAP_PRIVATE | MAP_POPULATE, fd, 0); auto *ex = (const Extent *)(m + 16);
  mmap((void *)Base, HeapSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
  off_t at = off_t(first[1]); // the header's extent is the first: the areas are known after it
  mmap((void *)ex[0].at, ex[0].size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, at);
  for (uint32_t i = 0; i < h().count; i++) mmap((void *)h().area[i].at, h().area[i].size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
  at += off_t(ex[0].size);
  // a small extent is read, a mapping costs more
  for (uint64_t i = 1; i < first[0]; at += off_t(ex[i].size), i++) if (ex[i].size <= 65536) { if (pread(fd, (void *)ex[i].at, ex[i].size, at) < 0) _exit(94); } else mmap((void *)ex[i].at, ex[i].size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, at);
  close(fd); return true;
}
int (*body)(int, char **); int body_n; char **body_v; const char *path_;
void run() { port::stack_guard_limit = 1; exit(body(body_n, body_v)); }
} // namespace
bool hack_image_on() { return on; }
void hack_boundary() {
  port::stack_guard_limit = 1; h().loaded = false; getcontext(&h().resume);
  if (*(volatile bool *)&h().loaded) return;
  h().loaded = true; save(path_); 
}
int hack_main(int n, char **v, int (*f)(int, char **)) {
  path_ = getenv("VCC_IMAGE"); if (!path_) return f(n, v);
  if (!access(path_, R_OK)) { if (!load(path_)) _exit(93); size_t tn; char *t = tls_at(tn); memcpy(t, h().tls, h().tls_n); memcpy(&__data_start, h().data, h().data_n); setcontext(&h().resume); _exit(92); }
  if (mmap((void *)Base, HeapSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == MAP_FAILED) _exit(91);
  { size_t n; char *t = tls_at(n); size_t d = size_t(&_end - &__data_start); data0 = (char *)__libc_malloc(d); tls0 = (char *)__libc_malloc(n); memcpy(data0, &__data_start, d); memcpy(tls0, t, n); }
  h().bump = up(Base + sizeof(Header), 4096); h().areas = Base + HeapSize; port::hack_reserve = reserve; void *stack = reserve(size_t{64} << 20); on = true; body = f; body_n = n; body_v = v;
  static ucontext_t c; getcontext(&c); c.uc_stack.ss_sp = stack; c.uc_stack.ss_size = size_t{64} << 20; c.uc_link = nullptr; makecontext(&c, run, 0); setcontext(&c); return 90;
}
extern "C" {
void *malloc(size_t n) { return on ? take(n) : __libc_malloc(n); }
void *calloc(size_t n, size_t s) { if (!on) return __libc_calloc(n, s); void *p = take(n * s); if (p) memset(p, 0, n * s); return p; }
void free(void *p) { if (!p) return; if (!in(p)) return __libc_free(p); if (have(p) & 1) return; unsigned c, s; block(have(p), c, s); *(void **)p = h().lists[c][s]; h().lists[c][s] = p; }
void *realloc(void *p, size_t n) { if (!p) return malloc(n); if (!in(p) && !on) return __libc_realloc(p, n); size_t k = in(p) ? have(p) : malloc_usable_size(p); if (in(p) && n <= k) return p; void *q = take(n); memcpy(q, p, k < n ? k : n); free(p); return q; }
static void *aligned(size_t a, size_t n) { char *p = (char *)take(n + a + 16); char *q = (char *)up(uintptr_t(p) + 16, a); ((size_t *)q)[-2] = up(n, 16) | 1; return q; }
void *memalign(size_t a, size_t n) { if (on) return aligned(a, n); return __libc_memalign(a, n); }
int posix_memalign(void **o, size_t a, size_t n) { *o = on ? aligned(a, n) : __libc_memalign(a, n); return *o ? 0 : ENOMEM; }
void *aligned_alloc(size_t a, size_t n) { if (on) return aligned(a, n); return __libc_memalign(a, n); }
}
