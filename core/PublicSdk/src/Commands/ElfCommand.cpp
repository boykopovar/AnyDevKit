#include "Commands/ElfCommand.hpp"
#include "IO/Files.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace AnyDevKit::PublicSdk {

namespace {

struct Segment {
    std::uint32_t Type;
    std::uint32_t Flags;
    std::uint64_t Offset;
    std::uint64_t Address;
    std::uint64_t FileSize;
    std::uint64_t MemorySize;
    std::uint64_t Alignment;
};

class ElfImage final {
public:
    explicit ElfImage(std::span<const std::byte> bytes): bytes(bytes) {}

    std::uint64_t Read(std::uint64_t offset, std::uint64_t size) const {
        Range(offset, size);
        std::uint64_t result = 0;
        for (std::uint64_t index = 0; index < size; ++index) result |= std::uint64_t(std::to_integer<unsigned>(bytes[static_cast<std::size_t>(offset + index)])) << (index * 8);
        return result;
    }

    void Range(std::uint64_t offset, std::uint64_t size) const {
        if (offset > bytes.size() || size > bytes.size() - offset) throw std::invalid_argument("ELF field exceeds file size");
    }

private:
    std::span<const std::byte> bytes;
};

void validate(std::span<const std::byte> bytes) {
    const ElfImage image(bytes);
    if (image.Read(0, 4) != 0x464c457f || image.Read(4, 1) != 2 || image.Read(5, 1) != 1 || image.Read(6, 1) != 1 || image.Read(7, 1) != 0) throw std::invalid_argument("Expected little-endian ELF64 System V image");
    for (std::uint64_t offset = 8; offset < 16; ++offset) if (image.Read(offset, 1) != 0) throw std::invalid_argument("Unsupported ELF identity padding");
    if (image.Read(16, 2) != 3 || image.Read(18, 2) != 62 || image.Read(20, 4) != 1 || image.Read(52, 2) != 64 || image.Read(54, 2) != 56 || image.Read(58, 2) != 64) throw std::invalid_argument("Unsupported ELF Loader header");
    const auto entry = image.Read(24, 8);
    const auto programOffset = image.Read(32, 8);
    const auto sectionOffset = image.Read(40, 8);
    const auto programCount = image.Read(56, 2);
    const auto sectionCount = image.Read(60, 2);
    if (programCount == 0 || sectionCount == 0) throw std::invalid_argument("ELF Loader requires program and section headers");
    image.Range(programOffset, programCount * 56);
    image.Range(sectionOffset, sectionCount * 64);
    std::vector<Segment> loads;
    std::vector<Segment> dynamics;

    for (std::uint64_t index = 0; index < programCount; ++index) {
        const auto offset = programOffset + index * 56;
        const Segment segment{static_cast<std::uint32_t>(image.Read(offset, 4)), static_cast<std::uint32_t>(image.Read(offset + 4, 4)), image.Read(offset + 8, 8), image.Read(offset + 16, 8), image.Read(offset + 32, 8), image.Read(offset + 40, 8), image.Read(offset + 48, 8)};
        if (segment.Type == 3 || segment.Type == 7) throw std::invalid_argument("ELF interpreter and thread-local segments are unsupported");
        if (segment.Type == 2) dynamics.push_back(segment);
        if (segment.Type != 1) continue;
        image.Range(segment.Offset, segment.FileSize);
        if (segment.FileSize > segment.MemorySize || segment.Alignment < 0x4000 || segment.Address % 0x4000 != segment.Offset % 0x4000) throw std::invalid_argument("Invalid 16 KiB ELF load segment");
        if ((segment.Flags & 3) == 3) throw std::invalid_argument("Writable executable ELF segment");
        loads.push_back(segment);
    }

    if (loads.empty() || std::ranges::min(loads, {}, &Segment::Address).Address != 0) throw std::invalid_argument("ELF Loader requires load segments starting at address zero");
    const auto contains = [&](std::uint64_t address, std::uint64_t size, std::uint32_t flags, bool fileOnly) {
        return std::ranges::any_of(loads, [&](const Segment& segment) {
            const auto extent = fileOnly ? segment.FileSize : segment.MemorySize;
            return (segment.Flags & flags) == flags && address >= segment.Address && address - segment.Address <= extent && size <= extent - (address - segment.Address);
        });
    };
    if (!contains(entry, 1, 1, true)) throw std::invalid_argument("ELF entry is outside executable load segments");

    for (std::uint64_t index = 0; index < sectionCount; ++index) {
        const auto header = sectionOffset + index * 64;
        const auto type = image.Read(header + 4, 4);
        const auto offset = image.Read(header + 24, 8);
        const auto size = image.Read(header + 32, 8);
        const auto entrySize = image.Read(header + 56, 8);
        if ((type == 14 || type == 15 || type == 16 || type == 9 || type == 19) && size != 0) throw std::invalid_argument("Unsupported ELF initialization or relocation section");
        if (type != 4 && type != 11) continue;
        if (entrySize != 24 || size % 24 != 0) throw std::invalid_argument("Invalid ELF relocation or dynamic symbol section");
        image.Range(offset, size);
        for (std::uint64_t location = offset + (type == 11 ? 24 : 0); location < offset + size; location += 24) {
            if (type == 4) {
                if (image.Read(location + 8, 8) != 8 || !contains(image.Read(location, 8), 8, 2, false)) throw std::invalid_argument("ELF Loader supports only writable R_X86_64_RELATIVE relocations");
            } else if (image.Read(location + 6, 2) == 0) throw std::invalid_argument("ELF contains an unresolved dynamic symbol");
        }
    }

    for (const auto& segment : dynamics) {
        if (segment.FileSize % 16 != 0) throw std::invalid_argument("Invalid ELF dynamic table");
        image.Range(segment.Offset, segment.FileSize);
        for (std::uint64_t offset = segment.Offset; offset < segment.Offset + segment.FileSize; offset += 16) {
            const auto tag = image.Read(offset, 8);
            if (tag == 1 || tag == 17 || tag == 23 || tag == 0x6fffe000) throw std::invalid_argument("ELF contains unsupported dynamic imports or relocations");
        }
    }
}

}

void ElfCommand::Run(std::string_view command, Arguments& arguments) {
    if (command != "elf-check") throw std::invalid_argument("Unsupported ElfCommand command");
    const auto input = Files::Path(arguments.Require("input"));
    arguments.Finish();
    validate(Files::Read(input));
}

}
