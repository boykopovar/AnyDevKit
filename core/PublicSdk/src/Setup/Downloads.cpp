#include "Setup/Downloads.hpp"
#include "Sha256.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <curl/curl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <type_traits>
#endif

namespace AnyDevKit::PublicSdk {

namespace {

struct CurlDeleter {
    void operator()(CURL* handle) const { curl_easy_cleanup(handle); }
};

using CurlHandle = std::unique_ptr<CURL, CurlDeleter>;

struct HeadersDeleter {
    void operator()(curl_slist* headers) const { curl_slist_free_all(headers); }
};

using Headers = std::unique_ptr<curl_slist, HeadersDeleter>;

template<class TValue>
void setOption(CURL* handle, CURLoption option, TValue value) {
    const auto status = curl_easy_setopt(handle, option, value);
    if (status != CURLE_OK) throw std::runtime_error("Cannot configure HTTPS: " + std::string(curl_easy_strerror(status)));
}

#ifdef __APPLE__
std::string appleCertificates() {
    CFArrayRef anchors = nullptr;
    if (SecTrustCopyAnchorCertificates(&anchors) != errSecSuccess || !anchors) throw std::runtime_error("Cannot read macOS trust anchors");
    std::unique_ptr<std::remove_pointer_t<CFArrayRef>, decltype(&CFRelease)> owner(anchors, CFRelease);
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    for (CFIndex index = 0; index < CFArrayGetCount(anchors); ++index) {
        const auto certificate = static_cast<SecCertificateRef>(CFArrayGetValueAtIndex(anchors, index));
        CFDataRef data = SecCertificateCopyData(certificate);
        if (!data) throw std::runtime_error("Cannot read macOS certificate");
        std::unique_ptr<std::remove_pointer_t<CFDataRef>, decltype(&CFRelease)> dataOwner(data, CFRelease);
        const auto* bytes = CFDataGetBytePtr(data);
        const auto length = static_cast<std::size_t>(CFDataGetLength(data));
        result += "-----BEGIN CERTIFICATE-----\n";
        std::size_t column = 0;
        for (std::size_t offset = 0; offset < length; offset += 3) {
            const auto first = bytes[offset];
            const auto second = offset + 1 < length ? bytes[offset + 1] : 0;
            const auto third = offset + 2 < length ? bytes[offset + 2] : 0;
            result += alphabet[first >> 2];
            result += alphabet[((first & 3) << 4) | (second >> 4)];
            result += offset + 1 < length ? alphabet[((second & 15) << 2) | (third >> 6)] : '=';
            result += offset + 2 < length ? alphabet[third & 63] : '=';
            column += 4;
            if (column == 64) { result += '\n'; column = 0; }
        }
        if (column) result += '\n';
        result += "-----END CERTIFICATE-----\n";
    }
    if (result.empty()) throw std::runtime_error("macOS trust store is empty");
    return result;
}
#endif

std::string encode(std::string_view text) {
    std::string result;
    constexpr char digits[] = "0123456789ABCDEF";
    for (const unsigned char character : text) {
        if ((character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '-' || character == '_' || character == '.') result += static_cast<char>(character);
        else {
            result += '%';
            result += digits[character >> 4];
            result += digits[character & 15];
        }
    }
    return result;
}

std::string filename(std::string_view url) {
    if (!url.starts_with("https://")) throw std::invalid_argument("HTTPS required: " + std::string(url));
    const auto path = url.find('/', 8);
    if (path == std::string_view::npos) throw std::invalid_argument("URL has no file name");
    const auto end = url.find_first_of("?#", path);
    const auto tail = url.substr(path, end == std::string_view::npos ? end : end - path);
    const auto slash = tail.rfind('/');
    const auto name = tail.substr(slash + 1);
    if (name.empty() || name == "." || name == ".." || name.find('%') != std::string_view::npos) throw std::invalid_argument("Invalid download file name");
    return std::string(name);
}

std::string digest(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot read download: " + path.string());
    const auto length = input.tellg();
    if (length < 0 || static_cast<std::uintmax_t>(length) > std::numeric_limits<std::size_t>::max()) throw std::runtime_error("Invalid download size");
    std::vector<std::byte> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) throw std::runtime_error("Cannot read download: " + path.string());
    const auto hash = Crypto::Sha256::Compute(bytes);
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (const auto byte : hash) {
        const auto value = std::to_integer<unsigned char>(byte);
        result += digits[value >> 4];
        result += digits[value & 15];
    }
    return result;
}

std::size_t writeMemory(char* bytes, std::size_t size, std::size_t count, void* context) {
    if (size && count > std::numeric_limits<std::size_t>::max() / size) return 0;
    auto& output = *static_cast<std::string*>(context);
    output.append(bytes, size * count);
    return size * count;
}

std::size_t writeFile(char* bytes, std::size_t size, std::size_t count, void* context) {
    if (size && count > std::numeric_limits<std::size_t>::max() / size) return 0;
    const auto length = size * count;
    auto& output = *static_cast<std::ofstream*>(context);
    output.write(bytes, static_cast<std::streamsize>(length));
    return output ? length : 0;
}

void perform(std::string_view url, curl_write_callback callback, void* context) {
    if (!url.starts_with("https://")) throw std::invalid_argument("HTTPS required: " + std::string(url));
    CurlHandle handle(curl_easy_init());
    if (!handle) throw std::runtime_error("Cannot initialize HTTPS");
    const auto address = std::string(url);
    setOption(handle.get(), CURLOPT_URL, address.c_str());
    setOption(handle.get(), CURLOPT_FOLLOWLOCATION, 1L);
    setOption(handle.get(), CURLOPT_PROTOCOLS_STR, "https");
    setOption(handle.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
    setOption(handle.get(), CURLOPT_FAILONERROR, 1L);
    setOption(handle.get(), CURLOPT_CONNECTTIMEOUT, 120L);
    setOption(handle.get(), CURLOPT_LOW_SPEED_TIME, 120L);
    setOption(handle.get(), CURLOPT_LOW_SPEED_LIMIT, 1L);
    setOption(handle.get(), CURLOPT_USERAGENT, "AnyDevKit-dependencies");
    setOption(handle.get(), CURLOPT_WRITEFUNCTION, callback);
    setOption(handle.get(), CURLOPT_WRITEDATA, context);
#ifdef __APPLE__
    static const std::string certificates = appleCertificates();
    curl_blob authorities{const_cast<char*>(certificates.data()), certificates.size(), CURL_BLOB_COPY};
    setOption(handle.get(), CURLOPT_CAINFO_BLOB, &authorities);
#endif
    Headers headers(curl_slist_append(nullptr, "Accept: application/vnd.github+json"));
    if (!headers) throw std::runtime_error("Cannot create HTTPS headers");
    if (address.starts_with("https://api.github.com/")) {
        if (const auto* token = std::getenv("GITHUB_TOKEN"); token && *token) {
            auto* next = curl_slist_append(headers.get(), (std::string("Authorization: Bearer ") + token).c_str());
            if (!next) throw std::runtime_error("Cannot create HTTPS headers");
            headers.release();
            headers.reset(next);
        }
    }
    setOption(handle.get(), CURLOPT_HTTPHEADER, headers.get());
    const auto status = curl_easy_perform(handle.get());
    if (status != CURLE_OK) throw std::runtime_error("HTTPS request failed: " + std::string(curl_easy_strerror(status)) + ": " + address);
}

bool validDigest(std::string_view value) {
    if (value.size() != 64) return false;
    for (const auto character : value) if (!(character >= '0' && character <= '9') && !(character >= 'a' && character <= 'f')) return false;
    return true;
}

}

nlohmann::json Downloads::Release(std::string_view repository, std::string_view version) {
    if (repository.empty() || repository.find("..") != std::string_view::npos) throw std::invalid_argument("Invalid release repository");
    const auto suffix = version == "latest" ? std::string("latest") : std::string("tags/") + encode(version);
    std::string bytes;
    perform("https://api.github.com/repos/" + std::string(repository) + "/releases/" + suffix, writeMemory, &bytes);
    const auto result = nlohmann::json::parse(bytes);
    if (result.at("draft").get<bool>() || result.at("prerelease").get<bool>()) throw std::runtime_error("Expected a published stable release: " + std::string(repository));
    return result;
}

DownloadSource Downloads::Asset(const nlohmann::json& release, std::string_view name) {
    std::optional<DownloadSource> result;
    for (const auto& entry : release.at("assets")) {
        if (entry.at("name").get<std::string>() != name) continue;
        if (result) throw std::runtime_error("Ambiguous release asset: " + std::string(name));
        const auto digestValue = entry.at("digest").get<std::string>();
        if (!digestValue.starts_with("sha256:") || !validDigest(std::string_view(digestValue).substr(7))) throw std::runtime_error("Missing SHA-256 for release asset: " + std::string(name));
        result = DownloadSource{entry.at("browser_download_url").get<std::string>(), digestValue.substr(7), entry.at("size").get<std::uint64_t>()};
    }
    if (!result) throw std::runtime_error("Missing release asset: " + std::string(name));
    return *result;
}

std::filesystem::path Downloads::Download(const DownloadSource& source, const std::filesystem::path& cache) {
    if (!validDigest(source.Digest)) throw std::invalid_argument("Invalid download SHA-256");
    const auto name = filename(source.Url);
    std::filesystem::create_directories(cache);
    const auto destination = cache / name;
    if (std::filesystem::exists(destination)) {
        if (!std::filesystem::is_regular_file(destination) || (source.Size && std::filesystem::file_size(destination) != *source.Size) || digest(destination) != source.Digest) throw std::runtime_error("Cached download does not match SHA-256: " + destination.string());
        std::cout << "Verified cache: " << name << '\n';
        return destination;
    }
    const auto temporary = cache / (name + ".partial");
    if (std::filesystem::exists(temporary)) throw std::runtime_error("Incomplete download already exists: " + temporary.string());
    std::cout << "Downloading " << name << std::endl;
    try {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Cannot create download: " + temporary.string());
        perform(source.Url, writeFile, &output);
        output.close();
        if (!output || (source.Size && std::filesystem::file_size(temporary) != *source.Size) || digest(temporary) != source.Digest) throw std::runtime_error("Download checksum or size mismatch: " + name);
        std::filesystem::rename(temporary, destination);
    } catch (...) {
        std::filesystem::remove(temporary);
        throw;
    }
    return destination;
}

}
