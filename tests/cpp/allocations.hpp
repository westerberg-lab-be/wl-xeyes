#pragma once

#include <cstddef>

/// How many times this test program has asked for heap memory, by any form of `operator new`, on any
/// thread. A direct call to `malloc` is not seen.
std::size_t allocations() noexcept;

/// What this thread asks for is not counted from now on: one that writes files may ask.
void leave_this_thread_out() noexcept;
