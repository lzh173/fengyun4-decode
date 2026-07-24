# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build

```bash
# Configure with CMake (MSVC on Windows)
cmake -B out/build/x64-Debug -G "Ninja" -DCMAKE_BUILD_TYPE=Debug

# Build
cmake --build out/build/x64-Debug

# The output DLL is installed to $SATDUMP_ROOT/lib/satdump/plugins/fengyun4_support.dll
```

Key CMake settings in `CMakeLists.txt`:
- C++17 required
- MSVC runtime: `MultiThreadedDLL` (must match SatDump core's Release CRT)
- Linked against `satdump_core.lib` at `D:/satdump/bin/satdump_core.lib`
- SatDump headers expected at `D:/satdump/include/satdump/`

## Plugin Architecture

This is a SatDump **plugin** (shared library loaded at runtime via `PLUGIN_LOADER` macro in `main.cpp`). The module `FY4LRITDataDecoderModule` extends `ProcessingModule` from SatDump core and handles FY-4 (Fengyun-4) satellite LRIT data decoding.

Key registrations:
- Module ID: `"fy4_lrit_data_decoder"`
- Input types: `DATA_FILE`, `DATA_STREAM`
- Output types: `DATA_FILE`

## Code Structure

```
CMakeLists.txt                        # Build config
main.cpp                              # Plugin entry point, PLUGIN_LOADER
fy4/
├── module_fy4_lrit_data_decoder.h    # Class declaration, enums (IS_ENCRYPTED, KEY_INDEX)
├── module_fy4_lrit_data_decoder.cpp  # process() - main dispatch (DAT vs LRIT), DAT file processing, UI
├── module_fy4_lrit_data_decoder_proc.cpp  # processLRITFile() - J2K decompression, image saving
├── lrit_header.h                     # FY-4 LRIT headers: KeyHeader (type 7), ImageInformationRecord (type 1)
├── dat_decryptor.h                   # DAT decryption interface: DES-ECB, header parsing, container detection
├── dat_decryptor.cpp                 # Full DES-ECB implementation (self-contained, no OpenSSL), key loading, filename parsing
└── data/
    ├── lrit_data.h                   # SegmentedLRITImageDecoder declaration, lrit_image_status enum
    └── segmented_decoder.cpp         # Segmented image reassembly
```

## Key Processing Flow

1. `process()` in `module_fy4_lrit_data_decoder.cpp`:
   - Detects `.dat` files vs LRIT CADU stream (by extension or magic byte `0x00`)
   - DAT path → `processDATFile()`: parse header, DES decrypt, detect container (HDF5/JPEG/etc.), save output
   - LRIT path → `::lrit::LRITDemux` → `processLRITFile()` per parsed file

2. `processLRITFile()` in `module_fy4_lrit_data_decoder_proc.cpp`:
   - Encrypted LRIT: DES decrypt payload, detect container (non-image → save to LRIT/, image → continue to image pipeline)
   - Unencrypted image: J2K decompress → segmented or full image → save to IMAGES/

## DAT Decryption (`dat_decryptor.cpp`)

- Self-contained DES-ECB implementation (all permutation tables inline)
- Key file format: `fy4/key.txt`, one key per line: `<index>:<hex_key>` or `<index>:ascii:<key>`
- Container signatures detected: HDF5, HDF4, NetCDF3/64, JPEG
- DAT header records: Type 7 (encryption info), Type 4 (filename + trailer), Type 2 (geo info, skipped)

## Encryption Handling

Encrypted files go to `LRIT_ENCRYPTED/` when decryption fails or key is missing. Successfully decrypted non-image containers go to `LRIT/`, images to `IMAGES/`. The `IS_ENCRYPTED` and `KEY_INDEX` custom flags control the LRIT file processing path.

## Key Dependencies

- `satdump_core` (lib): plugin system, module base, LRIT demux, image library, JPEG/J2K utils, logger, resource loading
- No external crypto libraries (DES is self-contained)
- No standard testing framework currently configured
