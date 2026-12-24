"""Index Odin source locations retained in an x64 fork PE and their decoded references."""

import argparse
import csv
import re
from pathlib import Path
from struct import Struct

import capstone
import pefile
from capstone.x86_const import X86_OP_MEM, X86_REG_RIP


SOURCE_LOCATION = Struct("<QQIIQQ")
ODIN_FILE = re.compile(rb"[\w .\\/:-]+\.odin")
ODIN_PROCEDURE = re.compile(rb"[a-zA-Z_$][\w.$:]*")


def locations(pe, image):
    base = pe.OPTIONAL_HEADER.ImageBase

    def text_at(pointer, length):
        offset = pointer - base
        if 0 < length <= 512 and 0 <= offset <= len(image) - length:
            return image[offset:offset + length]
        return b""

    for section in pe.sections:
        if section.Characteristics & 0x20000000:
            continue
        start = section.VirtualAddress
        end = min(start + section.SizeOfRawData, len(image))
        for rva in range(start, end - SOURCE_LOCATION.size + 1, 8):
            file_pointer, file_length, line, column, name_pointer, name_length = SOURCE_LOCATION.unpack_from(image, rva)
            if not (0 < line <= 50000 and 0 < column <= 512):
                continue
            filename = text_at(file_pointer, file_length)
            if not ODIN_FILE.fullmatch(filename):
                continue
            name = text_at(name_pointer, name_length)
            if ODIN_PROCEDURE.fullmatch(name):
                yield rva, (filename.decode("ascii"), line, column, name.decode("ascii"))


def references(pe, image, source_locations):
    decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
    decoder.detail = True
    decoder.skipdata = True
    for entry in pe.DIRECTORY_ENTRY_EXCEPTION:
        start, end = entry.struct.BeginAddress, entry.struct.EndAddress
        for instruction in decoder.disasm(image[start:end], start):
            if not instruction.id:
                continue
            for operand in instruction.operands:
                if operand.type != X86_OP_MEM or operand.mem.base != X86_REG_RIP:
                    continue
                target = instruction.address + instruction.size + operand.mem.disp
                if target in source_locations:
                    yield target, instruction.address, start


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    pe = pefile.PE(str(args.executable))
    if pe.FILE_HEADER.Machine != 0x8664 or not hasattr(pe, "DIRECTORY_ENTRY_EXCEPTION"):
        parser.error("Expected an x64 PE with an exception directory.")
    image = pe.get_memory_mapped_image()
    sources = dict(locations(pe, image))
    uses = {}
    for record, instruction, entry in references(pe, image, sources):
        uses.setdefault(record, set()).add((instruction, entry))
    with args.output.open("x", encoding="utf-8", newline="") as output:
        rows = csv.writer(output, delimiter="\t")
        rows.writerow(("source_file", "line", "column", "source_procedure", "record_rva", "reference_rva", "unwind_entry_rva"))
        for record, location in sorted(sources.items(), key=lambda item: item[1]):
            for instruction, entry in sorted(uses.get(record, {(None, None)})):
                rows.writerow((*location, f"0x{record:08x}",
                               f"0x{instruction:08x}" if instruction is not None else "",
                               f"0x{entry:08x}" if entry is not None else ""))
    print(f"Indexed {len(sources)} source locations, {len(uses)} with decoded references in PE unwind ranges.")


if __name__ == "__main__":
    main()
