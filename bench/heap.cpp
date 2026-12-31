// Counts the heap requests of the whole program. Linux also sees direct calls
// of the C functions. macOS sees operator new only.
#include <cstdlib>
#include <new>

#include "bench/counters.hpp"

#ifdef __linux__
extern "C" {
void* __real_malloc(std::size_t);
void* __real_calloc(std::size_t, std::size_t);
void* __real_realloc(void*, std::size_t);
void* __real_aligned_alloc(std::size_t, std::size_t);
int __real_posix_memalign(void**, std::size_t, std::size_t);

void* __wrap_malloc(std::size_t n) {
  heap::note();
  return __real_malloc(n);
}
void* __wrap_calloc(std::size_t n, std::size_t bytes) {
  heap::note();
  return __real_calloc(n, bytes);
}
void* __wrap_realloc(void* p, std::size_t bytes) {
  heap::note();
  return __real_realloc(p, bytes);
}
void* __wrap_aligned_alloc(std::size_t alignment, std::size_t bytes) {
  heap::note();
  return __real_aligned_alloc(alignment, bytes);
}
int __wrap_posix_memalign(void** p, std::size_t alignment, std::size_t bytes) {
  heap::note();
  return __real_posix_memalign(p, alignment, bytes);
}
}
#endif

namespace {
auto allocate(std::size_t bytes, std::size_t align = alignof(std::max_align_t))
    -> void* {
#ifndef __linux__
  heap::note();
#endif
  void* p{};
  if (::posix_memalign(&p, align, bytes ? bytes : 1)) throw std::bad_alloc();
  return p;
}
}  // namespace

void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void* operator new(std::size_t n, std::align_val_t a) {
  return allocate(n, std::size_t(a));
}
void* operator new[](std::size_t n, std::align_val_t a) {
  return allocate(n, std::size_t(a));
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }
void operator delete(void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, std::align_val_t) noexcept { std::free(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept {
  std::free(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept {
  std::free(p);
}
