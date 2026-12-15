#ifndef ANYDEVKIT_PUBLICSDK_SETUP_DOWNLOADS_HPP
#define ANYDEVKIT_PUBLICSDK_SETUP_DOWNLOADS_HPP

#include <cstdint>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>

namespace AnyDevKit::PublicSdk {

struct DownloadSource {
    std::string Url;
    std::string Digest;
    std::optional<std::uint64_t> Size;
};

class Downloads final {
public:
    static nlohmann::json Release(std::string_view repository, std::string_view version);
    static DownloadSource Asset(const nlohmann::json& release, std::string_view name);
    static std::filesystem::path Download(const DownloadSource& source, const std::filesystem::path& cache);
};

}

#endif
