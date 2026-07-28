#!/usr/bin/env python3
"""Fail when an STM32 firmware ELF escapes its frozen Flash partition."""

from __future__ import annotations

import argparse
import pathlib
import re
import subprocess
import sys


SECTION_PATTERN = re.compile(
    r"^\s*\d+\s+(?P<name>\S+)\s+"
    r"(?P<size>[0-9a-fA-F]+)\s+"
    r"(?P<vma>[0-9a-fA-F]+)\s+"
    r"(?P<lma>[0-9a-fA-F]+)\s+"
)


def parse_integer(value: str) -> int:
    """Parse a decimal or 0x-prefixed command-line integer."""
    return int(value, 0)


def tool_output(tool: str, *arguments: str) -> str:
    """Run one read-only binutils command and return its text output."""
    completed = subprocess.run(
        [tool, *arguments],
        check=True,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    return completed.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=pathlib.Path)
    parser.add_argument("--flash-origin", required=True, type=parse_integer)
    parser.add_argument("--flash-length", required=True, type=parse_integer)
    parser.add_argument("--vector-origin", required=True, type=parse_integer)
    parser.add_argument("--objdump", default="arm-none-eabi-objdump")
    parser.add_argument("--readelf", default="arm-none-eabi-readelf")
    arguments = parser.parse_args()

    if not arguments.elf.is_file():
        parser.error(f"ELF does not exist: {arguments.elf}")
    if arguments.flash_length <= 0:
        parser.error("Flash length must be positive")

    flash_end = arguments.flash_origin + arguments.flash_length
    section_text = tool_output(arguments.objdump, "-h", str(arguments.elf))
    sections: dict[str, tuple[int, int, int, bool]] = {}
    lines = section_text.splitlines()
    for index, line in enumerate(lines):
        match = SECTION_PATTERN.match(line)
        if match is None:
            continue
        flags = lines[index + 1] if index + 1 < len(lines) else ""
        sections[match.group("name")] = (
            int(match.group("size"), 16),
            int(match.group("vma"), 16),
            int(match.group("lma"), 16),
            "LOAD" in flags,
        )

    vector = sections.get(".isr_vector")
    failures: list[str] = []
    if vector is None:
        failures.append("missing .isr_vector")
    else:
        vector_size, vector_vma, vector_lma, vector_load = vector
        if vector_size == 0:
            failures.append("empty .isr_vector")
        if not vector_load:
            failures.append(".isr_vector is not loadable")
        if vector_vma != arguments.vector_origin:
            failures.append(
                f"vector VMA 0x{vector_vma:08X} != "
                f"0x{arguments.vector_origin:08X}"
            )
        if vector_lma != arguments.vector_origin:
            failures.append(
                f"vector LMA 0x{vector_lma:08X} != "
                f"0x{arguments.vector_origin:08X}"
            )

    loaded_flash_bytes = 0
    highest_flash_byte = arguments.flash_origin
    for name, (size, _vma, lma, loadable) in sections.items():
        if not loadable or size == 0:
            continue
        section_end = lma + size
        if lma < arguments.flash_origin or section_end > flash_end:
            failures.append(
                f"load section {name} [0x{lma:08X},0x{section_end:08X}) "
                "escapes Flash partition"
            )
            continue
        loaded_flash_bytes += size
        highest_flash_byte = max(highest_flash_byte, section_end)

    header_text = tool_output(arguments.readelf, "-h", str(arguments.elf))
    entry_match = re.search(r"Entry point address:\s*(0x[0-9a-fA-F]+)", header_text)
    if entry_match is None:
        failures.append("unable to parse ELF entry point")
        entry = 0
    else:
        entry = int(entry_match.group(1), 16)
        if entry < arguments.flash_origin or entry >= flash_end:
            failures.append(f"entry 0x{entry:08X} escapes Flash partition")

    if failures:
        for failure in failures:
            print(f"FAIL: {failure}", file=sys.stderr)
        return 1

    used_span = highest_flash_byte - arguments.flash_origin
    print(
        "PASS "
        f"elf={arguments.elf} "
        f"partition=[0x{arguments.flash_origin:08X},0x{flash_end:08X}) "
        f"vector=0x{arguments.vector_origin:08X} "
        f"entry=0x{entry:08X} "
        f"load_bytes={loaded_flash_bytes} span_bytes={used_span}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
