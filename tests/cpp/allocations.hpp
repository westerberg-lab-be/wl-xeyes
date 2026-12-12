#pragma once

#include <cstddef>

/// How many times this test program has asked for heap memory, by any form of `operator new`, on any
/// thread. A direct call to `malloc` is not seen.
std::size_t allocations() noexcept;
