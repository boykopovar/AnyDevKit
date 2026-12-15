import argparse
from pathlib import Path
import struct

parser = argparse.ArgumentParser()
parser.add_argument("elf", type=Path)
options = parser.parse_args()
data = options.elf.read_bytes()


def read(format, offset):
    size = struct.calcsize(format)
    if offset < 0 or offset + size > len(data):
        raise ValueError(f"ELF field outside file at {offset}")
    return struct.unpack_from(format, data, offset)


if data[:16] != b"\x7fELF\x02\x01\x01\x00" + bytes(8):
    raise ValueError("Expected little-endian ELF64 System V image")
header = read("<HHIQQQIHHHHHH", 16)
kind, machine, version, entry, programOffset, sectionOffset, _, headerSize, programSize, programCount, sectionSize, sectionCount, _ = header
if (kind, machine, version, headerSize, programSize, sectionSize) != (3, 62, 1, 64, 56, 64):
    raise ValueError("Unsupported ELF header")
if not programCount or not sectionCount:
    raise ValueError("ELF Loader requires program and section headers")
if programOffset + programSize * programCount > len(data) or sectionOffset + sectionSize * sectionCount > len(data):
    raise ValueError("ELF header table outside file")

segments = [read("<IIQQQQQQ", programOffset + index * programSize) for index in range(programCount)]
loads = [segment for segment in segments if segment[0] == 1]
if not loads:
    raise ValueError("ELF has no load segments")
if min(segment[3] for segment in loads) != 0:
    raise ValueError("ELF Loader requires load segments starting at address zero")
if any(segment[0] in (3, 7) for segment in segments):
    raise ValueError("ELF interpreter or thread-local segment is unsupported")
for _, flags, offset, address, _, fileSize, memorySize, alignment in loads:
    if fileSize > memorySize or offset + fileSize > len(data):
        raise ValueError("Invalid ELF load segment size")
    if alignment < 0x4000 or address % 0x4000 != offset % 0x4000:
        raise ValueError("ELF load segment is not 16 KiB aligned")
    if flags & 3 == 3:
        raise ValueError("Writable executable ELF segment")
if not any(flags & 1 and address <= entry < address + fileSize for _, flags, _, address, _, fileSize, _, _ in loads):
    raise ValueError("ELF entry is outside executable load segments")

relocations = 0
for index in range(sectionCount):
    _, kind, _, _, offset, size, _, _, _, entrySize = read("<IIQQQQIIQQ", sectionOffset + index * sectionSize)
    if kind in (9, 14, 15, 16, 19) and size:
        raise ValueError("Unsupported ELF initialization or relocation section")
    if kind == 4:
        if entrySize != 24 or size % entrySize or offset + size > len(data):
            raise ValueError("Invalid ELF relocation section")
        for location in range(offset, offset + size, entrySize):
            address, info, _ = read("<QQq", location)
            if info != 8:
                raise ValueError("ELF Loader supports only R_X86_64_RELATIVE relocations")
            if not any(flags & 2 and start <= address and address + 8 <= start + memorySize for _, flags, _, start, _, _, memorySize, _ in loads):
                raise ValueError("ELF relocation target is not writable")
            relocations += 1
    if kind == 11:
        if entrySize != 24 or size % entrySize or offset + size > len(data):
            raise ValueError("Invalid ELF dynamic symbol table")
        for location in range(offset + entrySize, offset + size, entrySize):
            if read("<H", location + 6)[0] == 0:
                raise ValueError("ELF contains an unresolved dynamic symbol")

for segment in segments:
    if segment[0] != 2:
        continue
    _, _, offset, _, _, size, _, _ = segment
    if size % 16 or offset + size > len(data):
        raise ValueError("Invalid ELF dynamic table")
    for location in range(offset, offset + size, 16):
        tag, _ = read("<qQ", location)
        if tag in (1, 17, 23, 0x6FFFE000):
            raise ValueError("ELF contains unsupported dynamic imports")

print(f"ELF Loader layout verified: {len(loads)} load segments, {relocations} relative relocations")
