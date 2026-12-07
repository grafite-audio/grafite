// GRAFITE - General-purpose Real-time Audio Framework
// Copyright (c) 2026 GRAFITE contributors.
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "processing_probe.hpp"

#include <cstddef>
#include <cstdlib>
#include <new>

namespace {
struct Counts {
    std::size_t allocations = 0;
    std::size_t deallocations = 0;
};
thread_local bool tracking = false;
thread_local Counts counts;

class Scope {
public:
    Scope() noexcept { counts = {}; tracking = true; }
    ~Scope() { tracking = false; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
};

void* allocate(std::size_t n, std::size_t alignment = 0)
{
    if (tracking) ++counts.allocations;
    void* ptr = nullptr;
    if (alignment) {
        if (posix_memalign(&ptr, alignment, n ? n : 1) != 0) ptr = nullptr;
    } else {
        ptr = std::malloc(n ? n : 1);
    }
    if (!ptr) throw std::bad_alloc();
    return ptr;
}

void release(void* ptr) noexcept
{
    if (tracking && ptr) ++counts.deallocations;
    std::free(ptr);
}
} // namespace

// Test executable only: intercept replaceable C++ allocation functions,
// not direct malloc/free, custom allocators or other threads.
void* operator new(std::size_t n) { return allocate(n); }
void* operator new[](std::size_t n) { return allocate(n); }
void* operator new(std::size_t n, std::align_val_t a)
{ return allocate(n, static_cast<std::size_t>(a)); }
void* operator new[](std::size_t n, std::align_val_t a)
{ return allocate(n, static_cast<std::size_t>(a)); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept
{ try { return ::operator new(n); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, const std::nothrow_t&) noexcept
{ try { return ::operator new[](n); } catch (...) { return nullptr; } }
void* operator new(std::size_t n, std::align_val_t a,
                   const std::nothrow_t&) noexcept
{ try { return ::operator new(n, a); } catch (...) { return nullptr; } }
void* operator new[](std::size_t n, std::align_val_t a,
                     const std::nothrow_t&) noexcept
{ try { return ::operator new[](n, a); } catch (...) { return nullptr; } }

void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, std::size_t) noexcept { release(p); }
void operator delete[](void* p, std::size_t) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{ release(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{ release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete(void* p, std::align_val_t, const std::nothrow_t&) noexcept
{ release(p); }
void operator delete[](void* p, std::align_val_t, const std::nothrow_t&) noexcept
{ release(p); }

int main()
{
    // Direct calls (not a potentially elided new expression) validate
    // the interceptor in the same build configuration as the probe.
    {
        Scope scope;
        auto* p = ::operator new(8);
        ::operator delete(p);
        auto* q = ::operator new[](32, std::align_val_t{64});
        ::operator delete[](q, std::align_val_t{64});
    }
    GRAFITE_CHECK(counts.allocations == 2 && counts.deallocations == 2);

    grafite::test::exercise_processing([](auto&& process) {
        {
            Scope scope;
            process();
        }
        GRAFITE_CHECK_MSG(counts.allocations == 0,
                          "C++ allocation during processing");
        GRAFITE_CHECK_MSG(counts.deallocations == 0,
                          "C++ deallocation during processing");
    });
}
