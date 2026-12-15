// SPDX-License-Identifier: MIT-0
#include "Runtime/Memchr.hpp"

extern "C" void* memchr(const void* source, int value, std::size_t count) {
    return AnyDevKitMemchr(source, value, count);
}
