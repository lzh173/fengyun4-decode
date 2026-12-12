#include "dat_decryptor.h"
#include <cstring>
#include <cctype>
#include <cstdio>
#include <algorithm>
#include "common/utils.h"

// Cross-platform strncasecmp: Windows uses _strnicmp, POSIX uses strncasecmp
#ifdef _WIN32
    #define strncasecmp _strnicmp
#endif

namespace fy4
{
namespace lrit
{

// ========================================================================
// DES permutation tables
// ========================================================================

static const int IP[64] = {
    58,50,42,34,26,18,10,2, 60,52,44,36,28,20,12,4,
    62,54,46,38,30,22,14,6, 64,56,48,40,32,24,16,8,
    57,49,41,33,25,17,9,1,  59,51,43,35,27,19,11,3,
    61,53,45,37,29,21,13,5, 63,55,47,39,31,23,15,7
};

static const int FP[64] = {
    40,8,48,16,56,24,64,32, 39,7,47,15,55,23,63,31,
    38,6,46,14,54,22,62,30, 37,5,45,13,53,21,61,29,
    36,4,44,12,52,20,60,28, 35,3,43,11,51,19,59,27,
    34,2,42,10,50,18,58,26, 33,1,41,9,49,17,57,25
};

static const int E[48] = {
    32,1,2,3,4,5,4,5, 6,7,8,9,8,9,10,11,
    12,13,12,13,14,15,16,17, 16,17,18,19,20,21,20,21,
    22,23,24,25,24,25,26,27, 28,29,28,29,30,31,32,1
};

static const int P[32] = {
    16,7,20,21,29,12,28,17, 1,15,23,26,5,18,31,10,
    2,8,24,14,32,27,3,9, 19,13,30,6,22,11,4,25
};

static const int PC1[56] = {
    57,49,41,33,25,17,9,1,  58,50,42,34,26,18,10,2,
    59,51,43,35,27,19,11,3, 60,52,44,36,
    63,55,47,39,31,23,15,7, 62,54,46,38,30,22,14,6,
    61,53,45,37,29,21,13,5, 28,20,12,4
};

static const int PC2[48] = {
    14,17,11,24,1,5,3,28, 15,6,21,10,23,19,12,4,
    26,8,16,7,27,20,13,2, 41,52,31,37,47,55,30,40,
    51,45,33,48,44,49,39,56, 34,53,46,42,50,36,29,32
};

static const int SHIFTS[16] = {
    1,1,2,2,2,2,2,2, 1,2,2,2,2,2,2,1
};

static const int S_BOXES[8][4][16] = {
    { {14,4,13,1,2,15,11,8,3,10,6,12,5,9,0,7},
      {0,15,7,4,14,2,13,1,10,6,12,11,9,5,3,8},
      {4,1,14,8,13,6,2,11,15,12,9,7,3,10,5,0},
      {15,12,8,2,4,9,1,7,5,11,3,14,10,0,6,13} },
    { {15,1,8,14,6,11,3,4,9,7,2,13,12,0,5,10},
      {3,13,4,7,15,2,8,14,12,0,1,10,6,9,11,5},
      {0,14,7,11,10,4,13,1,5,8,12,6,9,3,2,15},
      {13,8,10,1,3,15,4,2,11,6,7,12,0,5,14,9} },
    { {10,0,9,14,6,3,15,5,1,13,12,7,11,4,2,8},
      {13,7,0,9,3,4,6,10,2,8,5,14,12,11,15,1},
      {13,6,4,9,8,15,3,0,11,1,2,12,5,10,14,7},
      {1,10,13,0,6,9,8,7,4,15,14,3,11,5,2,12} },
    { {7,13,14,3,0,6,9,10,1,2,8,5,11,12,4,15},
      {13,8,11,5,6,15,0,3,4,7,2,12,1,10,14,9},
      {10,6,9,0,12,11,7,13,15,1,3,14,5,2,8,4},
      {3,15,0,6,10,1,13,8,9,4,5,11,12,7,2,14} },
    { {2,12,4,1,7,10,11,6,8,5,3,15,13,0,14,9},
      {14,11,2,12,4,7,13,1,5,0,15,10,3,9,8,6},
      {4,2,1,11,10,13,7,8,15,9,12,5,6,3,0,14},
      {11,8,12,7,1,14,2,13,6,15,0,9,10,4,5,3} },
    { {12,1,10,15,9,2,6,8,0,13,3,4,14,7,5,11},
      {10,15,4,2,7,12,9,5,6,1,13,14,0,11,3,8},
      {9,14,15,5,2,8,12,3,7,0,4,10,1,13,11,6},
      {4,3,2,12,9,5,15,10,11,14,1,7,6,0,8,13} },
    { {4,11,2,14,15,0,8,13,3,12,9,7,5,10,6,1},
      {13,0,11,7,4,9,1,10,14,3,5,12,2,15,8,6},
      {1,4,11,13,12,3,7,14,10,15,6,8,0,5,9,2},
      {6,11,13,8,1,4,10,7,9,5,0,15,14,2,3,12} },
    { {13,2,8,4,6,15,11,1,10,9,3,14,5,0,12,7},
      {1,15,13,8,10,3,7,4,12,5,6,11,0,14,9,2},
      {7,11,4,1,9,12,14,2,0,6,10,13,15,3,5,8},
      {2,1,14,7,4,10,8,13,15,12,9,0,3,5,6,11} }
};

// ========================================================================
// DES helper functions
// ========================================================================

static uint64_t permute(uint64_t value, const int *table, int nbits, int input_bits)
{
    uint64_t result = 0;
    for (int i = 0; i < nbits; i++)
    {
        result = (result << 1) | ((value >> (input_bits - table[i])) & 1);
    }
    return result;
}

static uint32_t rotate_left_28(uint32_t value, int shift)
{
    return ((value << shift) & 0x0FFFFFFF) | (value >> (28 - shift));
}

// Generate 16 round subkeys
static void build_subkeys(const uint8_t key[8], uint64_t subkeys[16])
{
    uint64_t key64 = 0;
    for (int i = 0; i < 8; i++)
    {
        key64 = (key64 << 8) | key[i];
    }
    uint64_t key56 = permute(key64, PC1, 56, 64);
    uint32_t c = (key56 >> 28) & 0x0FFFFFFF;
    uint32_t d = key56 & 0x0FFFFFFF;
    for (int i = 0; i < 16; i++)
    {
        c = rotate_left_28(c, SHIFTS[i]);
        d = rotate_left_28(d, SHIFTS[i]);
        uint64_t cd = ((uint64_t)c << 28) | d;
        subkeys[i] = permute(cd, PC2, 48, 56);
    }
}

static uint32_t feistel(uint32_t right, uint64_t subkey)
{
    uint64_t expanded = permute(right, E, 48, 32);
    uint64_t mixed = expanded ^ subkey;
    uint32_t result = 0;
    for (int i = 0; i < 8; i++)
    {
        int shift = 42 - i * 6;
        int chunk = (mixed >> shift) & 0x3F;
        int row = ((chunk & 0x20) >> 4) | (chunk & 0x01);
        int col = (chunk >> 1) & 0x0F;
        result = (result << 4) | S_BOXES[i][row][col];
    }
    return (uint32_t)permute(result, P, 32, 32);
}

// Decrypt a single 8-byte block (using reverse subkey order)
static void des_decrypt_block(const uint8_t block[8], const uint64_t subkeys[16], uint8_t out[8])
{
    uint64_t blk = 0;
    for (int i = 0; i < 8; i++)
    {
        blk = (blk << 8) | block[i];
    }
    uint64_t state = permute(blk, IP, 64, 64);
    uint32_t left = (state >> 32) & 0xFFFFFFFF;
    uint32_t right = state & 0xFFFFFFFF;
    for (int i = 15; i >= 0; i--)
    {
        uint32_t new_left = right;
        uint32_t new_right = left ^ feistel(right, subkeys[i]);
        left = new_left;
        right = new_right;
    }
    uint64_t preout = ((uint64_t)right << 32) | left;
    uint64_t plain = permute(preout, FP, 64, 64);
    for (int i = 7; i >= 0; i--)
    {
        out[i] = plain & 0xFF;
        plain >>= 8;
    }
}

// ========================================================================
// Public API: DES-ECB decryption
// ========================================================================

uint8_t *des_ecb_decrypt(const uint8_t *data, size_t len,
                         const uint8_t key[8], size_t *out_len)
{
    if (len == 0)
    {
        *out_len = 0;
        return nullptr;
    }

    uint64_t subkeys[16];
    build_subkeys(key, subkeys);

    size_t padded_len = ((len + 7) / 8) * 8;
    uint8_t *result = new uint8_t[padded_len];
    if (!result)
        return nullptr;

    uint8_t block[8];
    for (size_t i = 0; i < len; i += 8)
    {
        memset(block, 0, 8);
        size_t copy = len - i;
        if (copy > 8) copy = 8;
        memcpy(block, data + i, copy);
        des_decrypt_block(block, subkeys, result + i);
    }
    *out_len = padded_len;
    return result;
}

// ========================================================================
// Bit trimming
// ========================================================================

void trim_to_bits(uint8_t *data, size_t *len, uint64_t bit_length)
{
    size_t byte_len = (bit_length + 7) / 8;
    if (byte_len > *len)
        byte_len = *len;
    *len = byte_len;
    int remainder = bit_length % 8;
    if (remainder != 0 && byte_len > 0)
    {
        uint8_t mask = (0xFF << (8 - remainder)) & 0xFF;
        data[byte_len - 1] &= mask;
    }
}

// ========================================================================
// DAT header parsing
// ========================================================================

bool parse_dat_header(const uint8_t *data, size_t data_len, DATHeader &out)
{
    // 1. Minimum length check
    if (data_len < 16)
        return false;

    // 2. Magic check: first byte must be 0
    if (data[0] != 0)
        return false;

    // 3. Parse primary header
    out.primary_header_len = (data[1] << 8) | data[2];
    out.file_type          = data[3];
    out.total_header       = ((uint32_t)data[4]  << 24) |
                             ((uint32_t)data[5]  << 16) |
                             ((uint32_t)data[6]  << 8)  |
                              (uint32_t)data[7];
    out.data_bits = 0;
    for (int i = 8; i < 16; i++)
    {
        out.data_bits = (out.data_bits << 8) | data[i];
    }

    // 4. Boundary checks
    if (out.total_header > data_len)
        return false;
    if (out.primary_header_len > out.total_header)
        return false;

    // Reset optional fields
    out.key_number = -1;
    out.filename.clear();
    out.container_trailer.clear();

    // 5. Traverse secondary header records
    size_t cursor = out.primary_header_len;
    while (cursor + 3 <= out.total_header)
    {
        uint8_t  rec_type = data[cursor];
        uint16_t rec_len  = (data[cursor + 1] << 8) | data[cursor + 2];

        if (rec_len < 3)
            return false; // Minimum record length is 3
        if (cursor + rec_len > out.total_header)
            return false; // Out of bounds

        if (rec_type == (uint8_t)DATRecordType::ENCRYPTION && rec_len >= 6)
        {
            // Type 7: [type(1)] [len(2)] [reserved(2)] [key_number(1)] ...
            out.key_number = data[cursor + 5];
        }
        else if (rec_type == (uint8_t)DATRecordType::FILE_NAME)
        {
            // Type 4: [type(1)] [len(2)] [filename(125)] [trailer(11)] [reserved...]
            constexpr int name_offset = 3;
            constexpr int filename_length = 125;
            constexpr int trailer_length = 11;
            int name_max = (std::min)((int)rec_len - name_offset, filename_length);
            const char *name_start = (const char *)(data + cursor + name_offset);
            size_t name_len = strnlen(name_start, name_max);
            out.filename = std::string(name_start, name_len);

            const int trailer_start = name_offset + filename_length;
            if (trailer_start + trailer_length <= (int)rec_len)
            {
                out.container_trailer = std::string(
                    (const char *)(data + cursor + trailer_start), trailer_length);
            }
        }
        // Type 2 (geographic info) -- skipped

        cursor += rec_len;
    }

    return true;
}

// ========================================================================
// Container signature detection
// ========================================================================

static const ContainerSignature SIGNATURES[] = {
    {"HDF5",       (const uint8_t*)"\x89HDF\r\n\x1a\n", 8, ".h5",  false},
    {"HDF4",       (const uint8_t*)"\x0e\x03\x13\x01",   4, ".h4",  false},
    {"NetCDF3",    (const uint8_t*)"CDF\x01",             4, ".nc",  false},
    {"NetCDF3-64", (const uint8_t*)"CDF\x02",             4, ".nc4", false},
    {"PNG",        (const uint8_t*)"\x89PNG\r\n\x1a\n", 8, ".png", true},
    {"JPEG",       (const uint8_t*)"\xff\xd8\xff",        3, ".jpg", true},
    {nullptr, nullptr, 0, nullptr, false}
};

const ContainerSignature *detect_container(const uint8_t *data, size_t len,
                                           size_t *offset)
{
    for (const ContainerSignature *s = SIGNATURES; s->name != nullptr; s++)
    {
        for (size_t i = 0; i + s->sig_len <= len; i++)
        {
            if (memcmp(data + i, s->sig, s->sig_len) == 0)
            {
                *offset = i;
                return s;
            }
        }
    }
    return nullptr;
}

// ========================================================================
// Key loading and normalization
// ========================================================================

bool normalize_key(const char *str, uint8_t out[8])
{
    // Skip leading whitespace
    while (*str && isspace((unsigned char)*str))
        str++;

    // Check hex: prefix
    if (strncasecmp(str, "hex:", 4) == 0)
    {
        str += 4;
        char hex[33] = {};
        int j = 0;
        for (; *str && j < 32; str++)
        {
            if (isxdigit((unsigned char)*str))
                hex[j++] = *str;
            else if (!isspace((unsigned char)*str))
                break;
        }
        hex[j] = '\0';
        if (j != 16)
            return false;
        for (int i = 0; i < 8; i++)
        {
            unsigned int byte;
            sscanf(hex + i * 2, "%2x", &byte);
            out[i] = (uint8_t)byte;
        }
        return true;
    }

    // Check ascii: prefix
    if (strncasecmp(str, "ascii:", 6) == 0)
    {
        str += 6;
        while (*str && isspace((unsigned char)*str))
            str++;
        size_t len = strlen(str);
        if (len != 8)
            return false;
        memcpy(out, str, 8);
        return true;
    }

    // No prefix: auto-detect
    char compact[33] = {};
    int j = 0;
    for (; *str && j < 32; str++)
    {
        if (!isspace((unsigned char)*str))
            compact[j++] = *str;
    }
    compact[j] = '\0';

    if (j == 16)
    {
        // Try hex
        bool ok = true;
        for (int i = 0; i < 16; i++)
        {
            if (!isxdigit((unsigned char)compact[i]))
            {
                ok = false;
                break;
            }
        }
        if (ok)
        {
            for (int i = 0; i < 8; i++)
            {
                unsigned int byte;
                sscanf(compact + i * 2, "%2x", &byte);
                out[i] = (uint8_t)byte;
            }
            return true;
        }
    }

    if (j == 8)
    {
        // ASCII 8-char
        memcpy(out, compact, 8);
        return true;
    }

    return false;
}

int load_keys(const std::string &path,
              std::map<int, std::array<uint8_t, 8>> &out)
{
    std::ifstream file(path);
    if (!file.is_open())
        return 0;

    int count = 0;
    std::string line;
    while (std::getline(file, line))
    {
        // Trim whitespace
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos)
            continue;
        size_t end = line.find_last_not_of(" \t\r\n");
        line = line.substr(start, end - start + 1);

        // Skip comments and empty lines
        if (line.empty() || line[0] == '#')
            continue;

        // Parse "index:key" or "index:hex:key" or "index:ascii:key"
        size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;

        int index = 0;
        try
        {
            index = std::stoi(line.substr(0, colon));
        }
        catch (...)
        {
            continue; // Invalid index, skip
        }

        std::string key_str = line.substr(colon + 1);

        std::array<uint8_t, 8> key{};
        if (normalize_key(key_str.c_str(), key.data()))
        {
            out[index] = key;
            count++;
        }
    }
    return count;
}

// ========================================================================
// FY-4 filename parsing
// ========================================================================

static std::string trim_filename_padding(std::string value)
{
    while (!value.empty() && value.back() == '-')
        value.pop_back();
    return value;
}

bool FY4ImageProductInfo::is_l1_fdi_channel() const
{
    if (instrument != "AGRI" || level != "L1" || data_name != "FDI")
        return false;
    if (channel.size() != 4 || channel[0] != 'C')
        return false;
    if (start_timestamp.size() != 14)
        return false;

    return std::all_of(channel.begin() + 1, channel.end(), [](unsigned char c)
                       { return std::isdigit(c) != 0; });
}

bool FY4ImageProductInfo::is_l2_swci_mult() const
{
    return instrument == "AGRI" && level == "L2" &&
           data_name == "SWCI" && channel == "MULT" &&
           start_timestamp.size() == 14;
}

static bool has_trailer(const std::string &trailer, const char *expected, size_t expected_len)
{
    return trailer.size() == expected_len &&
           std::memcmp(trailer.data(), expected, expected_len) == 0;
}

FY4ProductDataType detect_fy4_product_data_type(const FY4ImageProductInfo &info,
                                                 const std::string &container_trailer)
{
    static constexpr char netcdf3_trailer[] =
        "\x00\x00\x0F\xFF\x00\x00\x0F\xFF\x4E\x43\x00";
    static constexpr char jpeg_trailer[] =
        "\x0D\xAC\x25\x1C\x5D\xC0\x84\xD0\x4A\x50\x47";
    static constexpr char png_trailer[] =
        "\x00\x00\x07\xFF\x00\x00\x07\xFF\x70\x6E\x67";
    static constexpr char evte_rgb888_trailer[] =
        "\x00\x00\x02\xA6\x00\x00\x02\xA6\x00\x00\x00";

    if (info.satellite == "FY4B" && info.region == "DISK" &&
        info.level == "L2" && info.data_name == "FHS" &&
        info.channel == "MULT" && info.projection == "GLL" &&
        info.resolution == "2000M" && info.version == "V0002" &&
        has_trailer(container_trailer, netcdf3_trailer, sizeof(netcdf3_trailer) - 1))
        return FY4ProductDataType::NETCDF3;

    if (info.satellite == "FY4B" && info.region == "REGC" &&
        info.projection == "GLL" && info.resolution == "1000M" &&
        info.version == "V0001" &&
        has_trailer(container_trailer, jpeg_trailer, sizeof(jpeg_trailer) - 1))
    {
        if ((info.level == "L1" && info.data_name == "FDI" && info.channel == "C002") ||
            (info.level == "L2" && info.data_name == "SWCI" && info.channel == "MULT"))
            return FY4ProductDataType::JPEG;
    }

    if (info.satellite == "FY4B" && info.region == "REGX" &&
        info.level == "L2" && info.channel == "MULT" &&
        info.projection == "GLL" && info.resolution == "4000M" &&
        info.version == "V0002" &&
        has_trailer(container_trailer, png_trailer, sizeof(png_trailer) - 1) &&
        (info.data_name == "CIX" || info.data_name == "QPE"))
        return FY4ProductDataType::PNG;

    if (info.satellite == "FY4C" && info.region == "AREA" &&
        info.level == "L2" && info.data_name == "EVTE" &&
        info.channel == "SING" && info.projection == "GLL" &&
        info.resolution == "008KM" && info.version == "V0001" &&
        has_trailer(container_trailer, evte_rgb888_trailer, sizeof(evte_rgb888_trailer) - 1))
        return FY4ProductDataType::RGB888;

    return FY4ProductDataType::UNKNOWN;
}

bool is_fy4c_evte_rgb888_product(const FY4ImageProductInfo &info,
                                 const std::string &container_trailer)
{
    return detect_fy4_product_data_type(info, container_trailer) ==
           FY4ProductDataType::RGB888;
}

bool parse_fy4_image_product_info(const std::string &raw_filename,
                                  FY4ImageProductInfo &out)
{
    auto parts = splitString(raw_filename, '_');
    if (parts.size() < 13)
        return false;

    out.satellite = trim_filename_padding(parts[0]);
    out.instrument = trim_filename_padding(parts[1]);
    out.region = parts[3];
    out.level = trim_filename_padding(parts[5]);
    out.data_name = trim_filename_padding(parts[6]);
    out.channel = parts[7];
    out.projection = parts[8];
    out.start_timestamp = parts[9].substr(0, 14);
    out.end_timestamp = parts[10].substr(0, 14);
    out.resolution = parts[11];
    out.version = trim_filename_padding(parts[12]);
    size_t extension = out.version.rfind('.');
    if (extension != std::string::npos)
        out.version = out.version.substr(0, extension);
    return true;
}

bool parse_fy4_filename(const std::string &raw_filename,
                        std::string &out_sat_name,
                        int &out_channel,
                        std::string &out_timestamp)
{
    FY4ImageProductInfo info;
    if (!parse_fy4_image_product_info(raw_filename, info))
        return false;

    out_sat_name = info.satellite;

    const std::string &ch_str = info.channel;
    if (ch_str.size() >= 2 && ch_str[0] == 'C')
    {
        try
        {
            out_channel = std::stoi(ch_str.substr(1));
        }
        catch (...)
        {
            out_channel = -1;
        }
    }
    else
    {
        out_channel = -1;
    }

    out_timestamp = info.start_timestamp;

    return true;
}

std::string make_image_filename(const std::string &raw_filename,
                                std::tm &scanTimestamp)
{
    std::string sat_name;
    int channel = -1;
    std::string timestamp;

    if (!parse_fy4_filename(raw_filename, sat_name, channel, timestamp))
    {
        return "";
    }

    // Convert "20260722074500" -> std::tm
    memset(&scanTimestamp, 0, sizeof(scanTimestamp));
    try
    {
        scanTimestamp.tm_year = std::stoi(timestamp.substr(0, 4)) - 1900;
        scanTimestamp.tm_mon  = std::stoi(timestamp.substr(4, 2)) - 1;
        scanTimestamp.tm_mday = std::stoi(timestamp.substr(6, 2));
        scanTimestamp.tm_hour = std::stoi(timestamp.substr(8, 2));
        scanTimestamp.tm_min  = std::stoi(timestamp.substr(10, 2));
        scanTimestamp.tm_sec  = std::stoi(timestamp.substr(12, 2));
    }
    catch (...)
    {
        return "";
    }

    // Build filename similar to getHRITImageFilename
    std::string utc_filename =
        sat_name + "_" + std::to_string(channel) + "_" +
        std::to_string(scanTimestamp.tm_year + 1900) +
        (scanTimestamp.tm_mon + 1 > 9 ? std::to_string(scanTimestamp.tm_mon + 1) : "0" + std::to_string(scanTimestamp.tm_mon + 1)) +
        (scanTimestamp.tm_mday > 9 ? std::to_string(scanTimestamp.tm_mday) : "0" + std::to_string(scanTimestamp.tm_mday)) + "T" +
        (scanTimestamp.tm_hour > 9 ? std::to_string(scanTimestamp.tm_hour) : "0" + std::to_string(scanTimestamp.tm_hour)) +
        (scanTimestamp.tm_min > 9 ? std::to_string(scanTimestamp.tm_min) : "0" + std::to_string(scanTimestamp.tm_min)) +
        (scanTimestamp.tm_sec > 9 ? std::to_string(scanTimestamp.tm_sec) : "0" + std::to_string(scanTimestamp.tm_sec)) + "Z";

    return utc_filename;
}

std::string make_output_stem(const std::string &dat_path)
{
    // Find last path separator
    size_t last_sep = dat_path.find_last_of("/\\");
    const char *basename = last_sep != std::string::npos
        ? dat_path.c_str() + last_sep + 1
        : dat_path.c_str();

    // Find extension
    const char *dot = strrchr(basename, '.');
    size_t stem_len;
    if (dot && dot != basename)
        stem_len = dot - basename;
    else
        stem_len = strlen(basename);

    return std::string(basename, stem_len);
}

} // namespace lrit
} // namespace fy4
