"""Align uniquely matching Windows x64 functions and their native references."""

import argparse
import csv
import hashlib
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path

import pefile
from capstone import CS_ARCH_X86, CS_GRP_CALL, CS_GRP_JUMP, CS_MODE_64, Cs
from capstone.x86_const import X86_OP_IMM, X86_OP_MEM, X86_REG_RIP


@dataclass
class Function:
    start: int
    end: int
    references: list


def index_image(path):
    image = pefile.PE(str(path))
    if image.FILE_HEADER.Machine != 0x8664 or not hasattr(image, "DIRECTORY_ENTRY_EXCEPTION"):
        raise ValueError(f"{path} has no Windows x64 unwind table")
    memory = image.get_memory_mapped_image()
    base = image.OPTIONAL_HEADER.ImageBase
    upper = base + image.OPTIONAL_HEADER.SizeOfImage
    functions = defaultdict(list)
    decoder = Cs(CS_ARCH_X86, CS_MODE_64)
    decoder.detail = True
    for record in image.DIRECTORY_ENTRY_EXCEPTION:
        start, end = record.struct.BeginAddress, record.struct.EndAddress
        data = bytearray(memory[start:end])
        if not data:
            continue
        references = []
        for instruction in decoder.disasm(bytes(data), start):
            offset = instruction.address - start
            for operand in instruction.operands:
                if operand.type == X86_OP_MEM and operand.mem.base == X86_REG_RIP:
                    index, size = instruction.disp_offset, instruction.disp_size
                    target = instruction.address + instruction.size + operand.mem.disp
                    kind = "rip"
                elif operand.type == X86_OP_IMM and (instruction.group(CS_GRP_CALL) or instruction.group(CS_GRP_JUMP)):
                    target = operand.imm
                    if start <= target < end:
                        continue
                    index, size = instruction.imm_offset, instruction.imm_size
                    kind = "call" if instruction.group(CS_GRP_CALL) else "branch"
                elif operand.type == X86_OP_IMM and base <= operand.imm < upper:
                    index, size = instruction.imm_offset, instruction.imm_size
                    target, kind = operand.imm - base, "absolute"
                else:
                    continue
                if size:
                    data[offset + index:offset + index + size] = bytes(size)
                    references.append((offset, target, kind))
        functions[hashlib.sha256(data).digest()].append(Function(start, end, references))
    return functions


def compare(old_image, new_image, output_prefix):
    older = index_image(old_image)
    newer = index_image(new_image)
    function_file = output_prefix.with_name(f"{output_prefix.name}-functions.tsv")
    reference_file = output_prefix.with_name(f"{output_prefix.name}-references.tsv")
    count = 0
    with function_file.open("w", encoding="utf-8", newline="") as functions, \
            reference_file.open("w", encoding="utf-8", newline="") as references:
        pairs = csv.writer(functions, delimiter="\t")
        alignments = csv.writer(references, delimiter="\t")
        pairs.writerow(("old", "new", "size"))
        alignments.writerow(("old", "new", "old_site", "new_site", "old_owner", "new_owner", "kind"))
        for fingerprint, prior in older.items():
            current = newer.get(fingerprint, [])
            if len(prior) != 1 or len(current) != 1:
                continue
            old, new = prior[0], current[0]
            pairs.writerow((hex(old.start), hex(new.start), hex(old.end - old.start)))
            count += 1
            for a, b in zip(old.references, new.references):
                old_offset, old_target, old_kind = a
                new_offset, new_target, new_kind = b
                if (old_offset, old_kind) == (new_offset, new_kind):
                    alignments.writerow((hex(old_target), hex(new_target), hex(old.start + old_offset),
                                         hex(new.start + new_offset), hex(old.start), hex(new.start), old_kind))
    print(f"Indexed {count} uniquely aligned functions in {function_file} and {reference_file}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("old_image", type=Path)
    parser.add_argument("new_image", type=Path)
    parser.add_argument("output_prefix", type=Path)
    args = parser.parse_args()
    compare(args.old_image, args.new_image, args.output_prefix)
