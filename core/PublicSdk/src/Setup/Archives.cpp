#include "Setup/Archives.hpp"
#include <archive.h>
#include <archive_entry.h>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace AnyDevKit::PublicSdk {

namespace {

struct ReaderDeleter {
    void operator()(archive* reader) const { archive_read_free(reader); }
};

using Reader = std::unique_ptr<archive, ReaderDeleter>;

std::filesystem::path safePath(std::string_view value) {
    if (value.empty() || value.front() == '/' || value.find('\\') != std::string_view::npos || value.find(':') != std::string_view::npos) throw std::runtime_error("Unsafe archive path: " + std::string(value));
    std::filesystem::path result;
    std::size_t start = 0;
    while (start < value.size()) {
        const auto end = value.find('/', start);
        const auto part = value.substr(start, end == std::string_view::npos ? end : end - start);
        if (part == "..") throw std::runtime_error("Unsafe archive path: " + std::string(value));
        if (!part.empty() && part != ".") result /= std::string(part);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return result;
}

void checkInside(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    const auto relative = candidate.lexically_relative(root);
    if (relative.empty() || relative.is_absolute()) throw std::runtime_error("Archive link escapes destination");
    for (const auto& part : relative) if (part == "..") throw std::runtime_error("Archive link escapes destination");
}

Reader open(const std::filesystem::path& source) {
    Reader reader(archive_read_new());
    if (!reader) throw std::runtime_error("Cannot create archive reader");
    archive_read_support_filter_all(reader.get());
    archive_read_support_format_all(reader.get());
    if (archive_read_open_filename(reader.get(), source.string().c_str(), 1024 * 1024) != ARCHIVE_OK) throw std::runtime_error("Cannot open archive: " + source.string());
    return reader;
}

void extract(archive* reader, const std::filesystem::path& destination, const Archives::Filter& filter) {
    const auto root = std::filesystem::absolute(destination).lexically_normal();
    std::filesystem::create_directories(root);
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> links;
    archive_entry* entry = nullptr;
    while (true) {
        const auto status = archive_read_next_header(reader, &entry);
        if (status == ARCHIVE_EOF) break;
        if (status != ARCHIVE_OK) throw std::runtime_error("Cannot read archive header: " + std::string(archive_error_string(reader)));
        const auto* name = archive_entry_pathname(entry);
        if (!name) throw std::runtime_error("Archive entry has no path");
        const auto relative = safePath(name);
        if (relative.empty()) continue;
        const auto selected = filter ? filter(relative) : std::optional(relative);
        if (!selected) {
            if (archive_read_data_skip(reader) != ARCHIVE_OK) throw std::runtime_error("Cannot skip archive entry");
            continue;
        }
        const auto output = root / safePath(selected->generic_string());
        checkInside(root, output);
        const auto* symlink = archive_entry_symlink(entry);
        const auto* hardlink = archive_entry_hardlink(entry);
        if (symlink || hardlink) {
            const auto linkName = std::string_view(symlink ? symlink : hardlink);
            if (linkName.empty() || linkName.front() == '/' || linkName.find('\\') != std::string_view::npos || linkName.find(':') != std::string_view::npos) throw std::runtime_error("Unsafe archive link");
            const auto target = (symlink ? output.parent_path() : root) / std::filesystem::path(std::string(linkName));
            const auto normalized = target.lexically_normal();
            checkInside(root, normalized);
            links.emplace_back(output, normalized);
        } else if (archive_entry_filetype(entry) == AE_IFDIR) {
            std::filesystem::create_directories(output);
        } else if (archive_entry_filetype(entry) == AE_IFREG) {
            std::filesystem::create_directories(output.parent_path());
            if (std::filesystem::exists(output)) throw std::runtime_error("Duplicate archive file: " + output.string());
            std::ofstream file(output, std::ios::binary | std::ios::trunc);
            if (!file) throw std::runtime_error("Cannot write archive file: " + output.string());
            std::vector<char> buffer(1024 * 1024);
            while (true) {
                const auto count = archive_read_data(reader, buffer.data(), buffer.size());
                if (count < 0) throw std::runtime_error("Cannot read archive data");
                if (count == 0) break;
                file.write(buffer.data(), count);
                if (!file) throw std::runtime_error("Cannot write archive data");
            }
            file.close();
            const auto mode = static_cast<std::filesystem::perms>(archive_entry_perm(entry) & 0777);
            std::filesystem::permissions(output, mode | std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, std::filesystem::perm_options::replace);
        } else throw std::runtime_error("Unsupported archive entry: " + std::string(name));
    }
    while (!links.empty()) {
        std::vector<std::pair<std::filesystem::path, std::filesystem::path>> remaining;
        for (const auto& [output, target] : links) {
            if (std::filesystem::is_regular_file(target)) {
                std::filesystem::create_directories(output.parent_path());
                if (std::filesystem::exists(output)) throw std::runtime_error("Duplicate archive link: " + output.string());
                std::filesystem::copy_file(target, output);
            } else remaining.emplace_back(output, target);
        }
        if (remaining.size() == links.size()) throw std::runtime_error("Unresolved archive links");
        links = std::move(remaining);
    }
}

void withDebianData(const std::filesystem::path& source, const std::function<void(archive*)>& operation) {
    auto reader = open(source);
    archive_entry* entry = nullptr;
    bool found = false;
    while (true) {
        const auto status = archive_read_next_header(reader.get(), &entry);
        if (status == ARCHIVE_EOF) break;
        if (status != ARCHIVE_OK) throw std::runtime_error("Cannot read Debian archive");
        const auto* name = archive_entry_pathname(entry);
        if (!name) throw std::runtime_error("Invalid Debian archive member");
        if (!std::string_view(name).starts_with("data.tar")) continue;
        if (found) throw std::runtime_error("Duplicate Debian data archive");
        found = true;
        const auto length = archive_entry_size(entry);
        if (length < 0 || static_cast<std::uintmax_t>(length) > std::numeric_limits<std::size_t>::max()) throw std::runtime_error("Invalid Debian data archive size");
        std::vector<char> bytes(static_cast<std::size_t>(length));
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            const auto count = archive_read_data(reader.get(), bytes.data() + offset, bytes.size() - offset);
            if (count <= 0) throw std::runtime_error("Truncated Debian data archive");
            offset += static_cast<std::size_t>(count);
        }
        Reader nested(archive_read_new());
        if (!nested) throw std::runtime_error("Cannot create Debian data reader");
        archive_read_support_filter_all(nested.get());
        archive_read_support_format_tar(nested.get());
        if (archive_read_open_memory(nested.get(), bytes.data(), bytes.size()) != ARCHIVE_OK) throw std::runtime_error("Cannot open Debian data archive");
        operation(nested.get());
    }
    if (!found) throw std::runtime_error("Debian package has no data archive");
}

}

void Archives::Extract(const std::filesystem::path& source, const std::filesystem::path& destination, const Filter& filter) {
    auto reader = open(source);
    extract(reader.get(), destination, filter);
}

void Archives::ExtractDebian(const std::filesystem::path& source, const std::filesystem::path& destination, bool includeHeaders) {
    withDebianData(source, [&](archive* reader) {
        extract(reader, destination, [includeHeaders](const std::filesystem::path& path) -> std::optional<std::filesystem::path> {
            const auto value = path.generic_string();
            if ((includeHeaders && value.starts_with("usr/include/")) || (value.starts_with("usr/share/doc/") && value.ends_with("/copyright"))) return path;
            return std::nullopt;
        });
    });
}

std::map<std::string, std::string> Archives::ReadDebianHeaders(const std::filesystem::path& source) {
    std::map<std::string, std::string> result;
    withDebianData(source, [&](archive* reader) {
        archive_entry* entry = nullptr;
        while (true) {
            const auto status = archive_read_next_header(reader, &entry);
            if (status == ARCHIVE_EOF) break;
            if (status != ARCHIVE_OK) throw std::runtime_error("Cannot read Debian data archive");
            const auto* name = archive_entry_pathname(entry);
            if (!name) throw std::runtime_error("Debian data entry has no path");
            const auto relative = safePath(name).generic_string();
            if (relative.starts_with("usr/include/") && archive_entry_filetype(entry) == AE_IFREG && !archive_entry_hardlink(entry)) {
                std::string bytes;
                std::array<char, 65536> buffer{};
                while (true) {
                    const auto count = archive_read_data(reader, buffer.data(), buffer.size());
                    if (count < 0) throw std::runtime_error("Cannot read Debian header");
                    if (count == 0) break;
                    bytes.append(buffer.data(), static_cast<std::size_t>(count));
                }
                if (!result.emplace(relative.substr(std::string_view("usr/include/").size()), std::move(bytes)).second) throw std::runtime_error("Duplicate Debian header");
            } else if (archive_read_data_skip(reader) != ARCHIVE_OK) throw std::runtime_error("Cannot skip Debian entry");
        }
    });
    return result;
}

}
