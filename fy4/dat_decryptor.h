#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <map>
#include <array>
#include <fstream>
#include <ctime>

namespace fy4
{
namespace lrit
{

// =========================================================================
// 1. DES-ECB decryption (self-contained, no external dependencies)
// =========================================================================

/**
 * Decrypt data using DES-ECB mode.
 * @param data      ciphertext pointer
 * @param len       ciphertext length in bytes
 * @param key       8-byte DES key
 * @param out_len   output: decrypted length (8-byte aligned)
 * @return          decrypted data (caller must delete[]), nullptr on failure
 */
uint8_t *des_ecb_decrypt(const uint8_t *data, size_t len,
                         const uint8_t key[8], size_t *out_len);

/**
 * Trim decrypted data to exact bit length.
 * @param data   data buffer (modified in-place on last byte)
 * @param len    in: current length, out: trimmed length
 * @param bits   effective bit count (from DAT header data_bits)
 */
void trim_to_bits(uint8_t *data, size_t *len, uint64_t bits);

// =========================================================================
// 2. DAT header structures
// =========================================================================

// Secondary header record types
enum class DATRecordType : uint8_t
{
    GEO_INFO    = 2,   // Geographic info
    FILE_NAME   = 4,   // Filename + container trailer
    ENCRYPTION  = 7,   // Encryption info (contains key_number)
};

// Parsed DAT header information
struct DATHeader
{
    uint16_t primary_header_len = 0;   // Primary header length (typically 16)
    uint8_t  file_type         = 0;    // File type
    uint32_t total_header      = 0;    // Total header length (incl. secondary)
    uint64_t data_bits         = 0;    // Effective data bits
    int      key_number        = -1;   // Key index (-1 = no encryption)
    std::string filename;              // Original filename (from the 125-byte Type 4 field)
    std::string container_trailer;     // 11-byte container trailer following the filename

    bool is_encrypted() const { return key_number >= 0; }
};

// Filename metadata used to distinguish usable AGRI L1 FDI channels from
// rendered higher-level products such as L2 SWCI composites.
struct FY4ImageProductInfo
{
    std::string satellite;
    std::string instrument;
    std::string region;
    std::string level;
    std::string data_name;
    std::string channel;
    std::string projection;
    std::string start_timestamp;
    std::string end_timestamp;
    std::string resolution;
    std::string version;

    bool is_l1_fdi_channel() const;
    bool is_l2_swci_mult() const;
};

enum class FY4ProductDataType
{
    UNKNOWN,
    NETCDF3,
    JPEG,
    PNG,
    RGB888,
};

/**
 * Parse DAT file header.
 * @param data       full file data
 * @param data_len   file length
 * @param out        output parsed result
 * @return true on success, false on invalid data or header out-of-bounds
 */
bool parse_dat_header(const uint8_t *data, size_t data_len, DATHeader &out);

// =========================================================================
// 3. Container signature detection
// =========================================================================

struct ContainerSignature
{
    const char *name;        // Human-readable name
    const uint8_t *sig;      // Signature bytes
    size_t sig_len;          // Signature length
    const char *extension;   // File extension (with dot, e.g. ".h5")
    bool is_image;           // Whether this is an image type
};

/**
 * Scan data for known container signatures.
 * @param data    data to scan
 * @param len     data length
 * @param offset  output: byte offset of the signature in data
 * @return matched signature descriptor, or nullptr if not found
 */
const ContainerSignature *detect_container(const uint8_t *data, size_t len,
                                           size_t *offset);

// =========================================================================
// 4. Key management
// =========================================================================

/**
 * Load key map from file.
 * @param path  key file path (e.g. "fy4/key.txt")
 * @param out   output index-to-key map
 * @return number of keys loaded
 *
 * File format (one key per line):
 *   - <index>:<hex_key>       e.g. 1:0123456789ABCDEF
 *   - <index>:hex:<hex_key>   e.g. 1:hex:0123456789ABCDEF
 *   - <index>:ascii:<key>     e.g. 1:ascii:12345678
 *   - <index>:<8ascii>        e.g. 1:12345678 (auto-detect 8-char as ASCII)
 *   - lines starting with # are comments
 */
int load_keys(const std::string &path,
              std::map<int, std::array<uint8_t, 8>> &out);

/**
 * Normalize a key string to 8-byte binary.
 * @param str  input string (supports hex:/ascii: prefix or auto-detect)
 * @param out  output 8-byte key
 * @return true on success
 */
bool normalize_key(const char *str, uint8_t out[8]);

// =========================================================================
// 5. FY-4 filename parsing and output construction
// =========================================================================

/**
 * Extract timestamp and satellite/instrument info from FY-4 raw filename.
 *
 * Raw filename format example:
 *   FY4B-_AGRI--_N_REGC_1050E_L1-_FDI-_C002_GLL_20260722074500_20260722075959_1000M_V0001
 *
 * Field positions (underscore-delimited):
 *   [0]=satellite ID, [1]=instrument, [4]=region,
 *   [7]=channel, [9]=observation start time, [10]=observation end time,
 *   [11]=resolution
 *
 * @param raw_filename   raw filename from Type 4 record (125-byte field)
 * @param out_sat_name   output: satellite name (e.g. "FY4B")
 * @param out_channel    output: channel number (parsed from "C002" as 2)
 * @param out_timestamp  output: timestamp string (YYYYMMDDHHMMSS format)
 * @return true on success
 */
bool parse_fy4_filename(const std::string &raw_filename,
                        std::string &out_sat_name,
                        int &out_channel,
                        std::string &out_timestamp);

/**
 * Parse the fixed-position FY-4 archive filename fields needed for product
 * generation. Returns false for malformed names.
 */
bool parse_fy4_image_product_info(const std::string &raw_filename,
                                  FY4ImageProductInfo &out);

FY4ProductDataType detect_fy4_product_data_type(const FY4ImageProductInfo &info,
                                                 const std::string &container_trailer);

bool is_fy4c_evte_rgb888_product(const FY4ImageProductInfo &info,
                                 const std::string &container_trailer);

/**
 * Build output image filename from DAT internal filename.
 * @param raw_filename    raw filename
 * @param scanTimestamp   output: parsed timestamp struct
 * @return formatted filename (e.g. "FY4B_AGRI_2_20260722T074500Z"),
 *         empty string on failure
 */
std::string make_image_filename(const std::string &raw_filename,
                                std::tm &scanTimestamp);

/**
 * Extract base name (without extension) from a .dat file path.
 * @param dat_path  .dat file path
 * @return stem (e.g. "data/FY4B_xxx.dat" -> "FY4B_xxx")
 */
std::string make_output_stem(const std::string &dat_path);

} // namespace lrit
} // namespace fy4
