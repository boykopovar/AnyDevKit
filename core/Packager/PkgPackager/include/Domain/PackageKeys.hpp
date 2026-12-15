#ifndef ANYDEVKIT_PKG_PACKAGEKEYS_HPP
#define ANYDEVKIT_PKG_PACKAGEKEYS_HPP

#include <array>
#include <cstddef>
#include <span>

namespace AnyDevKit::Pkg {

inline constexpr std::array<std::byte, 16> PlaintextImageSeed{
    std::byte{'P'}, std::byte{'P'}, std::byte{'R'}, std::byte{'P'}, std::byte{'L'}, std::byte{'A'}, std::byte{'I'}, std::byte{'N'},
    std::byte{'-'}, std::byte{'N'}, std::byte{'O'}, std::byte{'A'}, std::byte{'U'}, std::byte{'T'}, std::byte{'H'}, std::byte{'!'}
};

struct PackageKeys {
    std::array<std::array<std::byte, 384>, 7> PasscodeModuli{};
    std::array<std::byte, 384> MountModulus{};
    std::array<std::byte, 32> Passcode{};
    std::array<std::byte, 16> ImageSeed{};
};

}

#endif

