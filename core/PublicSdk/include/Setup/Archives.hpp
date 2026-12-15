#ifndef ANYDEVKIT_PUBLICSDK_SETUP_ARCHIVES_HPP
#define ANYDEVKIT_PUBLICSDK_SETUP_ARCHIVES_HPP

#include <filesystem>
#include <functional>
#include <optional>

namespace AnyDevKit::PublicSdk {

class Archives final {
public:
    using Filter = std::function<std::optional<std::filesystem::path>(const std::filesystem::path&)>;
    static void Extract(const std::filesystem::path& source, const std::filesystem::path& destination, const Filter& filter = {});
    static void ExtractDebian(const std::filesystem::path& source, const std::filesystem::path& destination);
};

}

#endif
