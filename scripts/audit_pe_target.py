#!/usr/bin/env python3
"""Inventory extracted Windows game images for Stage A; never load or run them."""

import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import sys

import pefile


DIRECTORIES = (
    "IMPORT", "DELAY_IMPORT", "EXPORT", "BASERELOC", "TLS", "EXCEPTION", "LOAD_CONFIG",
)


def text(raw):
    return raw.decode("ascii", errors="backslashreplace") if raw is not None else None


def imports(entries):
    return [
        {
            "dll": text(entry.dll),
            "symbols": [
                {"name": text(symbol.name), "ordinal": symbol.ordinal}
                for symbol in entry.imports
            ],
        }
        for entry in entries
    ]


def tls_info(pe):
    if not hasattr(pe, "DIRECTORY_ENTRY_TLS"):
        return None
    tls = pe.DIRECTORY_ENTRY_TLS.struct
    return {
        "template_size": tls.EndAddressOfRawData - tls.StartAddressOfRawData,
        "zero_fill_size": tls.SizeOfZeroFill,
        "index_va": tls.AddressOfIndex,
        "callback_table_va": tls.AddressOfCallBacks,
    }


def inspect_image(path):
    data = path.read_bytes()
    # Several C++ engine DLLs exceed pefile's default 8,192-export limit.
    # Keep a bound while allowing the range indexable by the 16-bit ordinal table.
    with pefile.PE(data=data, fast_load=True, max_symbol_exports=65536) as pe:
        reported_directories = {
            table.name.removeprefix("IMAGE_DIRECTORY_ENTRY_"): {
                "rva": table.VirtualAddress, "size": table.Size,
            }
            for table in pe.OPTIONAL_HEADER.DATA_DIRECTORY
            if table.name.startswith("IMAGE_DIRECTORY_ENTRY_")
            and table.name.removeprefix("IMAGE_DIRECTORY_ENTRY_") in DIRECTORIES
            and (table.VirtualAddress or table.Size)
        }
        pe.parse_data_directories(directories=[
            pefile.DIRECTORY_ENTRY[f"IMAGE_DIRECTORY_ENTRY_{name}"] for name in DIRECTORIES
        ])
        optional = pe.OPTIONAL_HEADER
        exports = getattr(pe, "DIRECTORY_ENTRY_EXPORT", None)
        return {
            "sha256": hashlib.sha256(data).hexdigest(),
            "file_size": len(data),
            "machine": pefile.MACHINE_TYPE.get(pe.FILE_HEADER.Machine, "unknown"),
            "machine_id": pe.FILE_HEADER.Machine,
            "format": "PE32" if optional.Magic == pefile.OPTIONAL_HEADER_MAGIC_PE else "PE32+",
            "dll": bool(pe.FILE_HEADER.IMAGE_FILE_DLL),
            "subsystem": optional.Subsystem,
            "image_base": optional.ImageBase,
            "image_size": optional.SizeOfImage,
            "entry_rva": optional.AddressOfEntryPoint,
            "dynamic_base": bool(optional.IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE),
            "large_address_aware": bool(pe.FILE_HEADER.IMAGE_FILE_LARGE_ADDRESS_AWARE),
            "relocations_stripped": bool(pe.FILE_HEADER.IMAGE_FILE_RELOCS_STRIPPED),
            "sections": [
                {
                    "name": text(section.Name.rstrip(b"\0")),
                    "rva": section.VirtualAddress,
                    "virtual_size": section.Misc_VirtualSize,
                    "raw_size": section.SizeOfRawData,
                    "permissions": "".join(
                        flag for flag, enabled in (
                            ("r", section.IMAGE_SCN_MEM_READ),
                            ("w", section.IMAGE_SCN_MEM_WRITE),
                            ("x", section.IMAGE_SCN_MEM_EXECUTE),
                        ) if enabled
                    ),
                }
                for section in pe.sections
            ],
            "directories": reported_directories,
            "imports": imports(getattr(pe, "DIRECTORY_ENTRY_IMPORT", [])),
            "delay_imports": imports(getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", [])),
            "export_table_counts": {
                "addresses": exports.struct.NumberOfFunctions,
                "names": exports.struct.NumberOfNames,
            } if exports else None,
            "exports": [
                {"name": text(symbol.name), "ordinal": symbol.ordinal,
                 "rva": symbol.address, "forwarder": text(symbol.forwarder)}
                for symbol in exports.symbols
            ] if exports else [],
            "base_relocations_by_type": dict(Counter(
                pefile.RELOCATION_TYPE.get(entry.type, str(entry.type))
                for block in getattr(pe, "DIRECTORY_ENTRY_BASERELOC", [])
                for entry in block.entries
            )),
            "tls": tls_info(pe),
            "warnings": pe.get_warnings(),
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("path", type=Path, help="a PE image or an extracted game directory")
    args = parser.parse_args()
    root = args.path
    if root.is_dir():
        paths = sorted(
            (path for path in root.rglob("*")
             if path.suffix.lower() in {".exe", ".dll", ".asi"} and path.is_file()),
            key=lambda path: path.relative_to(root).as_posix(),
        )
        if not paths:
            parser.error(f"no .exe, .dll or .asi files under {root}")
    else:
        paths = [root]
        root = root.parent

    images = {}
    errors = {}
    for path in paths:
        name = path.relative_to(root).as_posix()
        try:
            images[name] = inspect_image(path)
        except (OSError, pefile.PEFormatError) as exc:
            errors[name] = str(exc)

    json.dump({"images": images, "errors": errors}, sys.stdout, indent=2)
    print()
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
