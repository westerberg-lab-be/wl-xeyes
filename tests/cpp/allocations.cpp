#include "allocations.hpp"

#include <atomic>
#include <cstdlib>
#include <new>

// Every form is replaced, though the language would send most of them to the first: the address
// sanitizer brings its own for each one left out, uncounted, and then objects when ours frees it.

namespace {

std::atomic<std::size_t> count{0};
thread_local bool uncounted = false;

void* counted(std::size_t size) noexcept {
  if (!uncounted) ++count;
  return std::malloc(size ? size : 1);
}

void* counted(std::size_t size, std::align_val_t align) noexcept {
  if (!uncounted) ++count;
  const auto a = static_cast<std::size_t>(align);
  return std::aligned_alloc(a, size ? (size + a - 1) / a * a : a);
}

void* or_throw(void* p) {
  if (!p) throw std::bad_alloc();
  return p;
}

}  // namespace

std::size_t allocations() noexcept { return count.load(); }
void leave_this_thread_out() noexcept { uncounted = true; }

using std::align_val_t;
using std::nothrow_t;
using std::size_t;

void* operator new(size_t n) { return or_throw(counted(n)); }
void* operator new[](size_t n) { return or_throw(counted(n)); }
void* operator new(size_t n, const nothrow_t&) noexcept { return counted(n); }
void* operator new[](size_t n, const nothrow_t&) noexcept { return counted(n); }
void* operator new(size_t n, align_val_t a) { return or_throw(counted(n, a)); }
void* operator new[](size_t n, align_val_t a) { return or_throw(counted(n, a)); }
void* operator new(size_t n, align_val_t a, const nothrow_t&) noexcept { return counted(n, a); }
void* operator new[](size_t n, align_val_t a, const nothrow_t&) noexcept { return counted(n, a); }

void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
void operator delete(void* p, const nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const nothrow_t&) noexcept { std::free(p); }
void operator delete(void* p, align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, align_val_t) noexcept { std::free(p); }
void operator delete(void* p, size_t, align_val_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t, align_val_t) noexcept { std::free(p); }
void operator delete(void* p, align_val_t, const nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, align_val_t, const nothrow_t&) noexcept { std::free(p); }
