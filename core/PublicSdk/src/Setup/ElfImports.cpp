#include "Setup/ElfImports.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace AnyDevKit::PublicSdk {

namespace {

struct Section {
    std::uint32_t Type;
    std::uint64_t Offset;
    std::uint64_t Size;
    std::uint32_t Link;
    std::uint64_t Alignment;
    std::uint64_t EntrySize;
};

std::uint64_t read(std::span<const std::byte> bytes, std::size_t offset, std::size_t size) {
    if (offset > bytes.size() || size > bytes.size() - offset) throw std::runtime_error("Truncated ELF");
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size; ++i) value |= static_cast<std::uint64_t>(std::to_integer<unsigned char>(bytes[offset + i])) << (i * 8);
    return value;
}

void write(std::vector<std::byte>& bytes, std::size_t offset, std::size_t size, std::uint64_t value) {
    if (offset > bytes.size() || size > bytes.size() - offset) throw std::runtime_error("Truncated ELF");
    for (std::size_t i = 0; i < size; ++i) bytes[offset + i] = static_cast<std::byte>((value >> (i * 8)) & 0xff);
}

std::vector<std::byte> contents(const std::vector<std::byte>& bytes, const Section& section) {
    if (section.Offset > bytes.size() || section.Size > bytes.size() - section.Offset) throw std::runtime_error("Truncated ELF section");
    const auto start = bytes.begin() + static_cast<std::ptrdiff_t>(section.Offset);
    return {start, start + static_cast<std::ptrdiff_t>(section.Size)};
}

void replace(std::vector<std::byte>& bytes, Section& section, std::span<const std::byte> value) {
    const auto alignment = section.Alignment ? section.Alignment : 1;
    if (alignment > std::numeric_limits<std::size_t>::max() || value.size() > bytes.max_size() - bytes.size()) throw std::length_error("ELF section exceeds capacity");
    const auto remainder = bytes.size() % static_cast<std::size_t>(alignment);
    if (remainder) bytes.insert(bytes.end(), static_cast<std::size_t>(alignment) - remainder, std::byte{});
    section.Offset = bytes.size();
    section.Size = value.size();
    bytes.insert(bytes.end(), value.begin(), value.end());
}

void append(std::vector<std::byte>& bytes, std::size_t size, std::uint64_t value) {
    const auto offset = bytes.size();
    bytes.resize(offset + size);
    write(bytes, offset, size, value);
}

}

void ElfImports::Prepare(const std::filesystem::path& source, const std::filesystem::path& destination) {
    std::ifstream input(source, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot open ELF import: " + source.string());
    const auto length = input.tellg();
    if (length < 0 || static_cast<std::uintmax_t>(length) > std::numeric_limits<std::size_t>::max()) throw std::runtime_error("Invalid ELF import size");
    std::vector<std::byte> bytes(static_cast<std::size_t>(length));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) throw std::runtime_error("Cannot read ELF import");
    if (bytes.size() < 64 || read(bytes, 0, 4) != 0x464c457f || read(bytes, 4, 1) != 2 || read(bytes, 5, 1) != 1 || read(bytes, 16, 2) != 3 || read(bytes, 18, 2) != 62) throw std::runtime_error("Expected x86-64 ELF shared library: " + source.string());
    const auto tableOffset = read(bytes, 40, 8);
    const auto entrySize = read(bytes, 58, 2);
    const auto count = read(bytes, 60, 2);
    if (entrySize != 64 || count == 0 || tableOffset > bytes.size() || count > (bytes.size() - tableOffset) / 64) throw std::runtime_error("Invalid ELF section table");
    std::vector<Section> sections;
    for (std::size_t i = 0; i < count; ++i) {
        const auto offset = static_cast<std::size_t>(tableOffset) + i * 64;
        sections.push_back({static_cast<std::uint32_t>(read(bytes, offset + 4, 4)), read(bytes, offset + 24, 8), read(bytes, offset + 32, 8), static_cast<std::uint32_t>(read(bytes, offset + 40, 4)), read(bytes, offset + 48, 8), read(bytes, offset + 56, 8)});
    }
    std::size_t symbolIndex = sections.size();
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (sections[i].Type != 11) continue;
        if (symbolIndex != sections.size()) throw std::runtime_error("Expected one dynamic symbol table");
        symbolIndex = i;
    }
    if (symbolIndex == sections.size()) throw std::runtime_error("Expected one dynamic symbol table");
    auto& symbolSection = sections[symbolIndex];
    if (symbolSection.EntrySize != 24 || symbolSection.Size % 24 || symbolSection.Link >= count) throw std::runtime_error("Invalid ELF dynamic symbols");
    auto& stringSection = sections[symbolSection.Link];
    auto strings = contents(bytes, stringSection);
    auto symbols = contents(bytes, symbolSection);
    std::set<std::string> names;
    struct Candidate {
        std::string Name;
        std::array<std::byte, 24> Symbol;
    };
    std::vector<Candidate> candidates;
    constexpr std::string_view suffix = "_nid_postfix";
    for (std::size_t offset = 0; offset < symbols.size(); offset += 24) {
        const auto nameOffset = read(symbols, offset, 4);
        if (nameOffset >= strings.size()) throw std::runtime_error("Invalid ELF symbol name");
        const auto begin = strings.begin() + static_cast<std::ptrdiff_t>(nameOffset);
        const auto end = std::find(begin, strings.end(), std::byte{});
        if (end == strings.end()) throw std::runtime_error("Unterminated ELF symbol name");
        const std::string name(reinterpret_cast<const char*>(&*begin), static_cast<std::size_t>(end - begin));
        const auto info = read(symbols, offset + 4, 1);
        const auto other = read(symbols, offset + 5, 1);
        const auto section = read(symbols, offset + 6, 2);
        if (section) names.insert(name);
        if (section && (info >> 4 == 1 || info >> 4 == 2) && ((other & 3) == 0 || (other & 3) == 3)) {
            if (name.ends_with(suffix)) {
                Candidate candidate{name.substr(0, name.size() - suffix.size()), {}};
                std::copy_n(symbols.begin() + static_cast<std::ptrdiff_t>(offset), 24, candidate.Symbol.begin());
                candidates.push_back(std::move(candidate));
            }
        }
    }
    std::size_t added = 0;
    for (auto& candidate : candidates) {
        if (names.contains(candidate.Name)) continue;
        if (candidate.Name.empty() || strings.size() > std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("Invalid ELF alias");
        auto alias = std::vector<std::byte>(candidate.Symbol.begin(), candidate.Symbol.end());
        write(alias, 0, 4, strings.size());
        symbols.insert(symbols.end(), alias.begin(), alias.end());
        for (const char character : candidate.Name) strings.push_back(static_cast<std::byte>(character));
        strings.push_back(std::byte{});
        names.insert(candidate.Name);
        ++added;
    }
    if (added) {
        replace(bytes, symbolSection, symbols);
        replace(bytes, stringSection, strings);
        for (auto& section : sections) {
            if (section.Link != symbolIndex || section.Type != 0x6fffffff) continue;
            auto versions = contents(bytes, section);
            for (std::size_t i = 0; i < added; ++i) append(versions, 2, 1);
            replace(bytes, section, versions);
        }
        for (std::size_t i = 0; i < sections.size(); ++i) {
            const auto offset = static_cast<std::size_t>(tableOffset) + i * 64;
            write(bytes, offset + 24, 8, sections[i].Offset);
            write(bytes, offset + 32, 8, sections[i].Size);
        }
    }
    std::ofstream output(destination, std::ios::binary | std::ios::trunc);
    if (!output || !output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) throw std::runtime_error("Cannot write ELF import: " + destination.string());
}

}
