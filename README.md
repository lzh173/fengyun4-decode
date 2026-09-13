# fengyun4-decode

SatDump plugin for decoding FengYun-4 LRIT data.

## Disclaimer

This project is provided only for learning about data encoding and decoding principles. No real satellite reception data, operational data, or real decryption keys were used while writing or testing this code. The author makes no warranty and accepts no responsibility of any kind for any data decoded by this project, including its accuracy, completeness, availability, or suitability for any purpose.

## Features

- Decrypts encrypted FY-4 DAT payloads.
- Decodes FY-4 AGRI L1 FDI JPEG images, including C002.
- Handles FY-4 AGRI L2 SWCI MULT RGB JPEG products.
- Produces SatDump product output for viewing in the product viewer.
- Displays LRIT file reception progress.

## Build

The plugin is built against a local SatDump installation. On Windows, configure CMake with the installation directory:

```powershell
cmake -S . -B build -DSATDUMP_ROOT=D:/SatDump
cmake --build build --config Release
cmake --install build --config Release
```

The install step copies the plugin and `zz_fy4b_lrit_dat.json`. Restart SatDump after installation.

## DAT offline decoding

In SatDump's Offline Decoder, select `FengYun-4B LRIT`, set **Input level** to `dat`, select the encrypted `.dat` file, then start processing. The plugin decrypts the DAT payload and writes the decoded image or product files to the selected output directory.

## Decryption keys

Create `fy4/key.txt` locally. This file is ignored by Git and must never be committed.

Use one key per line, with the key number followed by a hexadecimal DES key:

```text
# key_number=16_hex_character_des_key
1:0123456789ABCDEF
```

Replace the example value with the key that you are authorized to use. Do not publish, share, or include operational keys in issues, commits, releases, or build artifacts.

## Tests

```powershell
ctest --test-dir build -C Release --output-on-failure
```
