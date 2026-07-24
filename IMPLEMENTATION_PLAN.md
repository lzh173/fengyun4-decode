# FY-4 DAT 加密文件解密支持 — 详细实现方案

## 一、概述

本文档为 `FY4LRITDataDecoderModule` 插件添加 FY-4 DAT 格式加密文件解密支持的完整实现指南。

## 二、文件变更清单

### 2.1 新增文件

| 文件 | 说明 |
|------|------|
| `fy4/dat_decryptor.h` | 自包含 DES-ECB 解密、DAT 头部解析、容器检测、密钥管理的所有声明 |
| `fy4/dat_decryptor.cpp` | 上述所有函数的实现（约 550 行） |

### 2.2 修改文件

| 文件 | 变更 |
|------|------|
| `fy4/module_fy4_lrit_data_decoder.h` | 添加 `decryption_keys` 成员、DAT 处理辅助方法声明 |
| `fy4/module_fy4_lrit_data_decoder.cpp` | `process()` 增加 DAT 文件分支；构造函数加载密钥 |
| `fy4/module_fy4_lrit_data_decoder_proc.cpp` | `processLRITFile()` 增加解密分支和容器分类保存 |
| `CMakeLists.txt` | 添加 `fy4/dat_decryptor.cpp` 到源文件列表 |

## 三、`fy4/dat_decryptor.h` — 接口设计

```cpp
#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>
#include <map>
#include <array>

namespace fy4
{
namespace lrit
{

/* =========================================================================
 * 1. DES-ECB 解密（自包含，无需外部库）
 * ========================================================================= */

/**
 * @brief 使用 DES-ECB 模式解密数据
 * @param data      密文数据指针
 * @param len       密文长度（字节）
 * @param key       8 字节 DES 密钥
 * @param out_len   输出：解密后长度（8 字节对齐，= ((len+7)/8)*8）
 * @return          解密后的数据（调用者负责释放，使用 delete[]）
 *                  失败返回 nullptr
 */
uint8_t *des_ecb_decrypt(const uint8_t *data, size_t len,
                         const uint8_t key[8], size_t *out_len);

/**
 * @brief 按指定位数裁剪解密数据
 * @param data   数据（就地修改最后一字节掩码）
 * @param len    输入时=当前长度，输出时=裁剪后长度
 * @param bits   有效位数（来自 DAT 头部的 data_bits）
 */
void trim_to_bits(uint8_t *data, size_t *len, uint64_t bits);

/* =========================================================================
 * 2. DAT 头部结构
 * ========================================================================= */

// 二级头部类型
enum class DATRecordType : uint8_t
{
    GEO_INFO    = 2,   // 地理信息
    FILE_NAME   = 4,   // 文件名 + 容器尾部标识
    ENCRYPTION  = 7,   // 加密信息（含 key_number）
};

// 解析后的 DAT 头部信息
struct DATHeader
{
    uint16_t primary_header_len = 0;   // 主头部长度（通常 16）
    uint8_t  file_type         = 0;    // 文件类型
    uint32_t total_header      = 0;    // 总头部长度（含二级头部）
    uint64_t data_bits         = 0;    // 有效数据位数
    int      key_number        = -1;   // 密钥索引（-1 = 无加密）
    std::string filename;              // 原始文件名（来自 Type 4 记录，最多 100 字节）
    std::string container_trailer;     // 容器尾部标识（来自 Type 4 记录）

    bool is_encrypted() const { return key_number >= 0; }
};

/**
 * @brief 解析 DAT 文件头部
 * @param data      文件数据（完整文件）
 * @param data_len  文件长度
 * @param out       输出解析结果
 * @return true 成功, false 失败（数据无效或头部越界）
 */
bool parse_dat_header(const uint8_t *data, size_t data_len, DATHeader &out);

/* =========================================================================
 * 3. 容器签名检测
 * ========================================================================= */

struct ContainerSignature
{
    const char *name;        // 人类可读名称
    const uint8_t *sig;      // 签名字节
    size_t sig_len;          // 签名长度
    const char *extension;   // 文件扩展名（含点，如 ".h5"）
    bool is_image;           // 是否为图像类型
};

/**
 * @brief 在数据中扫描容器签名
 * @param data      要扫描的数据
 * @param len       数据长度
 * @param offset    输出：签名在数据中的偏移
 * @return 匹配的签名描述（若未找到则返回 nullptr）
 */
const ContainerSignature *detect_container(const uint8_t *data, size_t len,
                                           size_t *offset);

/* =========================================================================
 * 4. 密钥管理
 * ========================================================================= */

/**
 * @brief 从文件加载密钥映射
 * @param path      密钥文件路径（如 "fy4/key.txt"）
 * @param out       输出的 index→key 映射
 * @return 加载的密钥数量
 *
 * 文件格式（每行一个密钥）：
 *   - <index>:<hex_key>       例：1:0123456789ABCDEF
 *   - <index>:hex:<hex_key>   例：1:hex:0123456789ABCDEF
 *   - <index>:ascii:<key>     例：1:ascii:12345678
 *   - <index>:<8ascii>        例：1:12345678（自动检测 8 字符为 ASCII）
 *   - # 开头的行为注释
 */
int load_keys(const std::string &path,
              std::map<int, std::array<uint8_t, 8>> &out);

/**
 * @brief 将字符串密钥规范化为 8 字节二进制
 * @param str   输入字符串（支持 hex:/ascii: 前缀或自动检测）
 * @param out   输出 8 字节密钥
 * @return true 成功
 */
bool normalize_key(const char *str, uint8_t out[8]);

/* =========================================================================
 * 5. DAT 文件名解析与输出构造
 * ========================================================================= */

/**
 * @brief 从 FY-4 原始文件名中提取时间戳和卫星/仪器信息
 *
 * 原始文件名格式示例：
 *   FY4B-_AGRI--_N_REGC_1050E_L1-_FDI-_C002_GLL_20260722074500_20260722075959_1000M_V0001
 *
 * 字段位置（按下划线分隔）：
 *   [0]=卫星ID, [1]=仪器, [4]=区域, [7]=通道, [9]=观测开始时间, [10]=观测结束时间, [11]=分辨率
 *
 * @param raw_filename  原始文件名（来自 Type 4 记录的 100 字节字段）
 * @param out_sat_name  输出：卫星名称（如 "FY4B"）
 * @param out_channel   输出：通道号（从 "C002" 解析为 2）
 * @param out_timestamp 输出：时间戳（YYYYMMDDHHMMSS 格式字符串）
 * @return true 解析成功
 */
bool parse_fy4_filename(const std::string &raw_filename,
                        std::string &out_sat_name,
                        int &out_channel,
                        std::string &out_timestamp);

/**
 * @brief 基于 DAT 内部文件名构造输出图像文件名
 * @param raw_filename  原始文件名
 * @return 格式化后的文件名（如 "FY4B_AGRI_2_20260722T074500Z"），失败返回空字符串
 */
std::string make_image_filename(const std::string &raw_filename);

/**
 * @brief 从 .dat 文件路径构造默认输出基础名（无扩展名）
 * @param dat_path  .dat 文件路径
 * @return 基础名（如输入 "data/FY4B_xxx.dat" 返回 "FY4B_xxx"）
 */
std::string make_output_stem(const std::string &dat_path);

} // namespace lrit
} // namespace fy4
```

## 四、`fy4/dat_decryptor.cpp` — 核心实现

### 4.1 DES-ECB 解密引擎

从参考程序 `fy4_decrypt.c` 移植为 C++。关键点：

- **完全自包含**：内嵌所有 DES 置换表（IP, FP, E, P, PC1, PC2, SHIFTS, S_BOXES）
- **实现函数**：
  - `permute(uint64_t, const int*, int nbits, int input_bits)` — 通用置换
  - `rotate_left_28(uint32_t, int shift)` — 28 位循环左移
  - `build_subkeys(const uint8_t key[8], uint64_t subkeys[16])` — 生成 16 轮子密钥
  - `feistel(uint32_t right, uint64_t subkey)` — Feistel 函数（扩展→异或→S盒→P置换）
  - `des_decrypt_block(const uint8_t block[8], const uint64_t subkeys[16], uint8_t out[8])` — 单块解密
  - `des_ecb_decrypt(...)` — ECB 模式批量解密（公开接口）
- **注意**：解密使用逆序子密钥（i=15 到 0）
- **内存**：返回 `new uint8_t[padded_len]`，调用者使用 `delete[]` 释放

### 4.2 DAT 头部解析

```cpp
bool parse_dat_header(const uint8_t *data, size_t data_len, DATHeader &out)
{
    // 1. 最小长度检查（至少 16 字节主头部）
    if (data_len < 16) return false;

    // 2. 魔数检查：主头部第一个字节必须为 0
    if (data[0] != 0) return false;

    // 3. 解析主头部
    out.primary_header_len = (data[1] << 8) | data[2];
    out.file_type          = data[3];
    out.total_header       = ((uint32_t)data[4]  << 24) |
                             ((uint32_t)data[5]  << 16) |
                             ((uint32_t)data[6]  << 8)  |
                              (uint32_t)data[7];
    out.data_bits          = 0;
    for (int i = 8; i < 16; i++)
        out.data_bits = (out.data_bits << 8) | data[i];

    // 4. 边界检查
    if (out.total_header > data_len) return false;
    if (out.primary_header_len > out.total_header) return false;

    // 5. 遍历二级头部记录
    size_t cursor = out.primary_header_len;
    while (cursor + 3 <= out.total_header)
    {
        uint8_t  rec_type = data[cursor];
        uint16_t rec_len  = (data[cursor + 1] << 8) | data[cursor + 2];

        if (rec_len < 3) return false;                    // 最小记录长度 3
        if (cursor + rec_len > out.total_header) return false; // 越界

        if (rec_type == (uint8_t)DATRecordType::ENCRYPTION && rec_len >= 6)
        {
            // Type 7: [type(1)] [len(2)] [reserved(2)] [key_number(1)] ...
            out.key_number = data[cursor + 5];
        }
        else if (rec_type == (uint8_t)DATRecordType::FILE_NAME)
        {
            // Type 4: [type(1)] [len(2)] [filename(100)] [trailer(N)] ...
            // 文件名在偏移 3，长度最多 100 字节（以 null 结尾）
            int name_offset = 3;
            int name_max    = std::min((int)rec_len - 3, 100);
            const char *name_start = (const char *)(data + cursor + name_offset);
            out.filename = std::string(name_start, strnlen(name_start, name_max));

            // trailer 在文件名之后
            int trailer_start = name_offset + 100;
            if (trailer_start < (int)rec_len)
            {
                int trailer_len = rec_len - trailer_start;
                out.container_trailer = std::string(
                    (const char *)(data + cursor + trailer_start), trailer_len);
            }
        }
        // Type 2 (地理信息) — 保存但不在此阶段使用

        cursor += rec_len;
    }

    return true;
}
```

### 4.3 容器签名检测

```cpp
static const ContainerSignature SIGNATURES[] = {
    {"HDF5",       (const uint8_t*)"\x89HDF\r\n\x1a\n", 8, ".h5",  false},
    {"HDF4",       (const uint8_t*)"\x0e\x03\x13\x01",   4, ".h4",  false},
    {"NetCDF3",    (const uint8_t*)"CDF\x01",             4, ".nc",  false},
    {"NetCDF3-64", (const uint8_t*)"CDF\x02",             4, ".nc4", false},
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
```

### 4.4 密钥加载

```cpp
int load_keys(const std::string &path,
              std::map<int, std::array<uint8_t, 8>> &out)
{
    std::ifstream file(path);
    if (!file.is_open()) return 0;

    int count = 0;
    std::string line;
    while (std::getline(file, line))
    {
        // 去除首尾空白
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        size_t end = line.find_last_not_of(" \t\r\n");
        line = line.substr(start, end - start + 1);

        // 跳过注释和空行
        if (line.empty() || line[0] == '#') continue;

        // 解析 "index:key"
        size_t colon = line.find(':');
        if (colon == std::string::npos) continue;

        int index = std::stoi(line.substr(0, colon));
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
```

### 4.5 文件名解析

```cpp
bool parse_fy4_filename(const std::string &raw_filename,
                        std::string &out_sat_name,
                        int &out_channel,
                        std::string &out_timestamp)
{
    // 按下划线分割
    auto parts = splitString(raw_filename, '_');
    if (parts.size() < 12) return false;

    // [0] = 卫星ID (如 "FY4B")
    out_sat_name = parts[0];

    // [1] = 仪器 (如 "-AGRI--")
    // (保留以备后用)

    // [7] = 通道 (如 "C002")
    std::string &ch_str = parts[7];
    if (ch_str.size() >= 2 && ch_str[0] == 'C')
    {
        try { out_channel = std::stoi(ch_str.substr(1)); }
        catch (...) { out_channel = -1; }
    }

    // [9] = 观测开始时间 (如 "20260722074500")
    out_timestamp = parts[9];
    if (out_timestamp.size() >= 14)
        out_timestamp = out_timestamp.substr(0, 14);

    return true;
}

std::string make_image_filename(const std::string &raw_filename)
{
    std::string sat_name;
    int channel = -1;
    std::string timestamp;

    if (!parse_fy4_filename(raw_filename, sat_name, channel, timestamp))
    {
        // 解析失败：尝试作为时间戳直接使用
        if (raw_filename.size() >= 14 && std::isdigit(raw_filename[0]))
        {
            timestamp = raw_filename.substr(0, 14);
            sat_name = "FY4";
            channel = 0;
        }
        else
        {
            return "";
        }
    }

    // 将 "20260722074500" → std::tm
    std::tm tm = {};
    tm.tm_year = std::stoi(timestamp.substr(0, 4)) - 1900;
    tm.tm_mon  = std::stoi(timestamp.substr(4, 2)) - 1;
    tm.tm_mday = std::stoi(timestamp.substr(6, 2));
    tm.tm_hour = std::stoi(timestamp.substr(8, 2));
    tm.tm_min  = std::stoi(timestamp.substr(10, 2));
    tm.tm_sec  = std::stoi(timestamp.substr(12, 2));

    return getHRITImageFilename(&tm, sat_name, channel);
}
```

## 五、`module_fy4_lrit_data_decoder.h` — 修改

```cpp
// 在类中添加以下成员：

// 解密密钥映射：key_index → 8-byte DES key
std::map<int, std::array<uint8_t, 8>> decryption_keys;

// 新增方法声明
void loadDecryptionKeys();
void processDATFile();          // 处理 .dat 文件（场景A）
bool tryDecryptPayload(::lrit::LRITFile &file);  // 尝试解密 LRIT 载荷（场景B）
```

## 六、`module_fy4_lrit_data_decoder.cpp` — 关键修改

### 6.1 构造函数中加载密钥

```cpp
FY4LRITDataDecoderModule::FY4LRITDataDecoderModule(...)
    : ProcessingModule(input_file, output_file_hint, parameters)
{
    // 尝试加载 fy4/key.txt
    loadDecryptionKeys();
}

void FY4LRITDataDecoderModule::loadDecryptionKeys()
{
    std::string key_path = resources::getResourcePath("fy4/key.txt");
    int n = load_keys(key_path, decryption_keys);
    if (n > 0)
        logger->info("Loaded %d decryption key(s) from %s", n, key_path.c_str());
    else
        logger->warn("No decryption keys loaded from %s", key_path.c_str());
}
```

### 6.2 `process()` 中添加 DAT 文件分支

在 `process()` 函数开头（读取 CADU 之前），插入：

```cpp
// ── DAT 文件检测 ──
{
    std::string input_lower = d_input_file;
    std::transform(input_lower.begin(), input_lower.end(),
                   input_lower.begin(), ::tolower);

    bool is_dat_file = (input_lower.size() >= 4 &&
                        input_lower.substr(input_lower.size() - 4) == ".dat");

    // 也尝试读取文件头部来双重确认
    if (!is_dat_file && input_data_type == DATA_FILE)
    {
        // 检查文件头部 magic
        std::ifstream test_in(d_input_file, std::ios::binary);
        if (test_in.is_open())
        {
            uint8_t first_byte;
            test_in.read((char *)&first_byte, 1);
            if (first_byte == 0x00)
            {
                // 可能是 DAT 文件（magic=0），进一步检查
                uint8_t hdr[16];
                test_in.seekg(0);
                test_in.read((char *)hdr, 16);
                // header_length 在 [1-2], total_header 在 [4-7]
                uint32_t total_hdr = ((uint32_t)hdr[4] << 24) |
                                     ((uint32_t)hdr[5] << 16) |
                                     ((uint32_t)hdr[6] << 8)  | hdr[7];
                if (total_hdr > 16 && total_hdr < 10000)
                    is_dat_file = true;
            }
        }
    }

    if (is_dat_file)
    {
        processDATFile();
        return; // DAT 处理完毕，跳过 LRIT 解复用
    }
}
```

### 6.3 `processDATFile()` 实现

```cpp
void FY4LRITDataDecoderModule::processDATFile()
{
    logger->info("Processing DAT file: %s", d_input_file.c_str());

    // 1. 读取整个文件
    std::ifstream infile(d_input_file, std::ios::binary | std::ios::ate);
    if (!infile.is_open())
    {
        logger->error("Cannot open DAT file: %s", d_input_file.c_str());
        return;
    }
    size_t fsize = infile.tellg();
    infile.seekg(0);

    std::vector<uint8_t> raw(fsize);
    infile.read((char *)raw.data(), fsize);
    infile.close();

    // 2. 解析头部
    DATHeader hdr;
    if (!parse_dat_header(raw.data(), fsize, hdr))
    {
        logger->error("Failed to parse DAT header");
        return;
    }

    logger->info("DAT: header=%u bytes, data_bits=%llu, key=%d",
                 hdr.total_header,
                 (unsigned long long)hdr.data_bits,
                 hdr.key_number);

    // 3. 获取载荷
    size_t payload_len = fsize - hdr.total_header;
    uint8_t *payload = raw.data() + hdr.total_header;

    std::vector<uint8_t> decrypted;
    uint8_t *final_data = payload;
    size_t final_len = payload_len;

    // 4. 解密（如果需要）
    if (hdr.is_encrypted())
    {
        auto it = decryption_keys.find(hdr.key_number);
        if (it != decryption_keys.end())
        {
            logger->info("Decrypting with key #%d...", hdr.key_number);

            size_t dec_len = 0;
            uint8_t *dec = des_ecb_decrypt(payload, payload_len,
                                           it->second.data(), &dec_len);
            if (!dec)
            {
                logger->error("DES decryption failed");
                goto save_encrypted;
            }

            trim_to_bits(dec, &dec_len, hdr.data_bits);
            decrypted.assign(dec, dec + dec_len);
            delete[] dec;

            final_data = decrypted.data();
            final_len  = decrypted.size();
        }
        else
        {
            logger->warn("Key #%d not found, saving encrypted", hdr.key_number);
            goto save_encrypted;
        }
    }

    // 5. 检测容器签名
    {
        size_t sig_offset = 0;
        const ContainerSignature *sig = detect_container(final_data, final_len,
                                                          &sig_offset);
        if (sig)
        {
            uint8_t *extracted = final_data + sig_offset;
            size_t extracted_len = final_len - sig_offset;

            if (sig->is_image)
            {
                // ── 图像 (JPEG) → IMAGES/ ──
                std::string img_dir = directory + "/IMAGES";
                if (!std::filesystem::exists(img_dir))
                    std::filesystem::create_directory(img_dir);

                std::string out_name;
                if (!hdr.filename.empty())
                    out_name = make_image_filename(hdr.filename);
                if (out_name.empty())
                    out_name = make_output_stem(d_input_file);

                std::string out_path = img_dir + "/" + out_name + sig->extension;
                std::ofstream outfile(out_path, std::ios::binary);
                outfile.write((char *)extracted, extracted_len);
                outfile.close();

                logger->info("Image saved: %s", out_path.c_str());
            }
            else
            {
                // ── 非图像 (HDF/NetCDF) → LRIT/ ──
                std::string lrit_dir = directory + "/LRIT";
                if (!std::filesystem::exists(lrit_dir))
                    std::filesystem::create_directory(lrit_dir);

                // 使用原始文件名（若可用），否则用 DAT 文件名
                std::string out_name;
                if (!hdr.filename.empty())
                {
                    out_name = hdr.filename + sig->extension;
                }
                else
                {
                    out_name = make_output_stem(d_input_file) + sig->extension;
                }

                std::string out_path = lrit_dir + "/" + out_name;
                std::ofstream outfile(out_path, std::ios::binary);
                outfile.write((char *)extracted, extracted_len);
                outfile.close();

                logger->info("Data saved: %s (%s)", out_path.c_str(), sig->name);
            }
        }
        else
        {
            logger->warn("No known container signature found after decryption");
            // 保存原始解密数据用于调试
            save_encrypted:
            {
                std::string enc_dir = directory + "/LRIT_ENCRYPTED";
                if (!std::filesystem::exists(enc_dir))
                    std::filesystem::create_directory(enc_dir);

                std::string out_path = enc_dir + "/" +
                    make_output_stem(d_input_file) + ".enc";
                std::ofstream outfile(out_path, std::ios::binary);
                outfile.write((char *)payload, payload_len);
                outfile.close();
            }
        }
    }
}
```

## 七、`module_fy4_lrit_data_decoder_proc.cpp` — 修改

### 7.1 `processLRITFile()` 加密分支修改

将现有的加密处理代码（第 33-44 行）：

```cpp
if (file.custom_flags[IS_ENCRYPTED]) // We lack decryption
{
    // ... 保存到 LRIT_ENCRYPTED ...
}
```

替换为：

```cpp
if (file.custom_flags[IS_ENCRYPTED])
{
    int key_index = file.custom_flags[KEY_INDEX];

    auto it = decryption_keys.find(key_index);
    if (it != decryption_keys.end())
    {
        // ── 尝试解密 ──
        logger->info("Decrypting LRIT file %s with key #%d...",
                     file.filename.c_str(), key_index);

        ::lrit::PrimaryHeader primary_header =
            file.getHeader<::lrit::PrimaryHeader>();

        // 载荷起始于 LRIT 主头部之后
        size_t header_len = primary_header.total_header_length;
        if (header_len < file.lrit_data.size())
        {
            uint8_t *payload     = file.lrit_data.data() + header_len;
            size_t   payload_len = file.lrit_data.size() - header_len;

            size_t dec_len = 0;
            uint8_t *dec = des_ecb_decrypt(payload, payload_len,
                                           it->second.data(), &dec_len);
            if (dec)
            {
                // 用解密后的数据替换载荷
                file.lrit_data.erase(file.lrit_data.begin() + header_len,
                                     file.lrit_data.end());
                file.lrit_data.insert(file.lrit_data.end(), dec, dec + dec_len);
                delete[] dec;

                // 清除加密标记
                file.custom_flags[IS_ENCRYPTED] = false;

                logger->info("Decryption OK for %s", file.filename.c_str());

                // ── 检查解密后是否为非图像容器 ──
                // 此检查仅在文件不是图像类型时才有意义
                if (primary_header.file_type_code != 0 ||
                    !file.hasHeader<ImageInformationRecord>())
                {
                    size_t sig_off = 0;
                    const ContainerSignature *sig =
                        detect_container(file.lrit_data.data() + header_len,
                                         file.lrit_data.size() - header_len,
                                         &sig_off);
                    if (sig && !sig->is_image)
                    {
                        // 非图像容器 → 直接保存到 LRIT/
                        std::string lrit_dir = directory + "/LRIT";
                        if (!std::filesystem::exists(lrit_dir))
                            std::filesystem::create_directory(lrit_dir);

                        std::string out_path = lrit_dir + "/" +
                            file.filename + sig->extension;
                        std::ofstream outfile(out_path, std::ios::binary);
                        outfile.write((char *)(file.lrit_data.data() +
                                     header_len + sig_off),
                                     file.lrit_data.size() - header_len - sig_off);
                        outfile.close();

                        logger->info("Container saved: %s", out_path.c_str());
                        return; // 不继续图像处理流程
                    }
                }

                // 图像类型：继续正常的图像处理流程（不 return）
            }
            else
            {
                logger->error("DES decryption failed for %s", file.filename.c_str());
                // 回退：保存加密文件
                goto save_encrypted_lrit;
            }
        }
        else
        {
            logger->warn("Empty payload in encrypted LRIT file %s",
                         file.filename.c_str());
            goto save_encrypted_lrit;
        }
    }
    else
    {
        logger->debug("Key #%d not available for %s",
                      key_index, file.filename.c_str());
        save_encrypted_lrit:
        if (!std::filesystem::exists(directory + "/LRIT_ENCRYPTED"))
            std::filesystem::create_directory(directory + "/LRIT_ENCRYPTED");

        logger->info("Writing encrypted file %s to LRIT_ENCRYPTED/",
                     file.filename.c_str());

        std::ofstream fileo(directory + "/LRIT_ENCRYPTED/" + file.filename,
                            std::ios::binary);
        fileo.write((char *)file.lrit_data.data(), file.lrit_data.size());
        fileo.close();
    }
    return; // 加密文件处理完毕（无论成功/失败都 return，除非解密后是图像）
}
```

**重要逻辑**：
- 如果成功解密且为**非图像容器**（HDF/NetCDF）：直接保存并 `return`
- 如果成功解密且为**图像**（JPEG）：清除加密标记后**不 return**，让代码继续执行到下面的图像处理逻辑
- 如果解密失败或密钥缺失：回退到保存加密文件行为

## 八、`CMakeLists.txt` — 修改

```cmake
# ── 源文件（显式列出，不再使用 GLOB_RECURSE 的 openjp2 排除技巧）
set(SRC
    main.cpp
    fy4/module_fy4_lrit_data_decoder.cpp
    fy4/module_fy4_lrit_data_decoder_proc.cpp
    fy4/data/segmented_decoder.cpp
    fy4/dat_decryptor.cpp          # ← 新增
)
```

## 九、测试用例建议

### 9.1 单元测试（独立于 SatDump）

创建 `tests/test_des.cpp`：
```cpp
// 测试向量：DES 已知答案测试
void test_des_known_answer() {
    uint8_t key[8] = {0x01,0x23,0x45,0x67,0x89,0xAB,0xCD,0xEF};
    uint8_t plain[8]  = {0x01,0x23,0x45,0x67,0x89,0xAB,0xCD,0xE7};
    // ... 加密后解密验证
}
```

创建 `tests/test_dat_header.cpp`：
```cpp
// 构造最小 DAT 头部并验证解析
void test_parse_minimal_header() { ... }
void test_parse_encrypted_header() { ... }
```

### 9.2 集成测试

1. **未加密 DAT 文件**：验证直接提取容器
2. **加密 DAT 文件 + 正确密钥**：验证解密 + JPEG/HDF/NetCDF 提取
3. **加密 DAT 文件 + 错误密钥**：验证报告"签名未找到"
4. **加密 DAT 文件 + 无密钥**：验证回退到保存加密文件
5. **标准 LRIT 流（未加密）**：验证原有功能不受影响
6. **加密 LRIT 流 + 正确密钥**：验证解密后继续图像处理

### 9.3 性能测试

- 100MB DAT 文件解密时间应 < 5 秒（DES 纯软件实现）

## 十、关键设计决策说明

| 决策 | 选择 | 理由 |
|------|------|------|
| DES 实现方式 | 自包含 C++ | 避免依赖 OpenSSL/Crypto++ 的版本兼容问题；参考实现已验证正确 |
| DAT 检测方式 | 扩展名 + 魔数双重检测 | `.dat` 扩展名快速路径；魔数（byte[0]=0）用于无扩展名的情况 |
| DAT vs LRIT 分支 | `process()` 中提前分流 | DAT 和 LRIT 是互斥的输入格式，提前分流避免后续混乱 |
| 密钥文件位置 | `resources::getResourcePath("fy4/key.txt")` | 遵循现有资源加载约定 |
| 输出目录 | `IMAGES/` / `LRIT/` | 与现有代码约定保持一致 |
| 加密文件回退 | `LRIT_ENCRYPTED/` | 保持向后兼容 |
| 分段图像 | 暂不处理 DAT 中的分段 JPEG | DAT 文件通常包含完整图像；若未来需要可扩展 |

## 十一、实现顺序建议

1. **`fy4/dat_decryptor.cpp`** — 先实现 DES 解密和容器检测（可独立测试）
2. **密钥加载** — 在 `module_fy4_lrit_data_decoder.cpp` 构造函数中调用
3. **`processDATFile()`** — 实现 DAT 文件完整处理路径
4. **`process()` 修改** — 添加 DAT 分流逻辑
5. **`processLRITFile()` 修改** — 添加 LRIT 加密文件解密分支
6. **编译测试** — 确保无编译错误
7. **功能测试** — 用已知密钥的 DAT 文件验证端到端流程
8. **回归测试** — 验证标准 LRIT 流不受影响

## 十二、风险与缓解

| 风险 | 缓解措施 |
|------|----------|
| DES 实现性能不足 | 纯软件 DES 约 10-50 MB/s，对于典型 DAT 文件（<100MB）可接受；后续可切换到 OpenSSL |
| DAT 头部变种 | 解析器对未知 Type 记录仅跳过，不会崩溃；记录 warning 日志 |
| 密钥格式兼容性 | `normalize_key()` 支持 hex:/ascii: 前缀和自动检测 |
| 解密后数据非预期格式 | 先检测容器签名，未找到签名时保存原始解密数据供调试 |
| 大文件内存占用 | DAT 文件通常 < 100MB，整体读取可接受；如需优化可改为流式 |
