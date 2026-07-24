# AGENTS.md

## Build & verify

```bash
cmake -B out/build/x64-Debug -G "Ninja" -DCMAKE_BUILD_TYPE=Debug
cmake --build out/build/x64-Debug
```

MSVC runtime must be `MultiThreadedDLL` (Release CRT) to match SatDump core — mixing Debug/Release CRT crashes.

Linked against `D:/satdump/bin/satdump_core.lib`; headers at `D:/satdump/include/satdump/`.

No test framework configured.

## Architecture

SatDump **plugin** (shared library, `PLUGIN_LOADER` in `main.cpp`). Module ID `"fy4_lrit_data_decoder"`, input `DATA_FILE|DATA_STREAM`, output `DATA_FILE`.

### File roles

| File | Purpose |
|------|---------|
| `main.cpp` | Plugin entry, `REGISTER_MODULE_EXTERNAL` |
| `fy4/module_fy4_lrit_data_decoder.*` | `process()` dispatch (DAT vs LRIT), `processDATFile()`, `drawUI()`, key loading |
| `fy4/module_fy4_lrit_data_decoder_proc.cpp` | `processLRITFile()` — J2K decompression, segmented image assembly |
| `fy4/dat_decryptor.*` | Self-contained DES-ECB, DAT header parser, container signature detection, key/name parsing |
| `fy4/lrit_header.h` | LRIT `KeyHeader` (type 7, encryption detect), `ImageInformationRecord` (type 1) |
| `fy4/data/` | `SegmentedLRITImageDecoder`, `lrit_image_status` enum |

### Processing flow

```
process()
  ├─ .dat detection (extension or magic byte 0x00)
  │   └─ processDATFile()
  │       read → parse_header → validate total_header → decrypt → detect_container → save/display
  └─ LRIT CADU stream
      └─ LRITDemux → processLRITFile() per file
          ├─ encrypted: DES decrypt payload → container detect (non-image→LRIT/, image→continue)
          └─ image: J2K decompress → segmented or full → save to IMAGES/
```

## Critical patterns (easily missed)

### DAT header stripping
`processDATFile()`: `payload = raw.data() + hdr.total_header`. If `total_header < 16`, the code auto-scans raw file for container signatures to determine the real payload start — **never assume `total_header` from the file is valid**.

### No `goto save_encrypted`
The current design **always** proceeds to container detection after decryption (success or failure). Failed decryption falls through to raw payload detection, not to a save-encrypted path. There is no output with `.dat` extension.

### drawUI texture init guard
`drawUI()` has a `if (!dec->textureBuffer)` guard so worker-thread pre-allocated buffers are not overwritten. When adding images to `all_wip_images` from `processDATFile()`, allocate `textureBuffer` with RGBA data, set `hasToUpdate=true`, leave `textureID=0` (drawUI creates the GL texture).

### Container save extension rule
When saving non-image containers (HDF/NetCDF), replace any existing filename extension with the detected one — never blindly append (avoids `.HDF.h5`).

### Key file
Keys loaded from `resources::getResourcePath("fy4/key.txt")`. Format: `<index>:<hex_key>` or `<index>:ascii:<key>`. One per line, `#` comments.

### Container signatures (order matters)
Checked in this order: HDF5, HDF4, NetCDF3, NetCDF3-64, JPEG. First match wins. Only JPEG is `is_image=true`.

### DES implementation
Self-contained (no OpenSSL). All permutation tables inline. Subkey order reversed for decryption (i=15→0). Padding: 8-byte aligned, trimmed by `data_bits` from DAT header.

### LRIT encryption detection
In `onParseHeader` callback: `KeyHeader.key != 0` sets `IS_ENCRYPTED` + `KEY_INDEX` custom flags.

## Key SatDump APIs used

- `image::decompress_jpeg(data, len)` — memory JPEG → Image
- `image::decompress_j2k_openjp2(data, len)` — memory J2K → Image
- `image::save_img(img, path)` — saves with configured format (appends extension)
- `image::image_to_rgba(img, buffer)` — fills uint32_t RGBA buffer for UI
- `resources::getResourcePath(rel)` — resolves resource files
- `::lrit::LRITDemux` — CADU→LRITFile demuxer, 1012-byte frames
