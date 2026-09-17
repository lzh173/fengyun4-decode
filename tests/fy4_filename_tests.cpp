#include "fy4/dat_decryptor.h"

#include <iostream>
#include <string>
#include <vector>

namespace
{
    bool expect(bool condition, const std::string &message)
    {
        if (condition)
            return true;

        std::cerr << "FAILED: " << message << '\n';
        return false;
    }
}

int main()
{
    using namespace fy4::lrit;

    const std::string l1_fdi =
        "FY4B-_AGRI--_N_REGC_1050E_L1-_FDI-_C002_GLL_20260814041500_20260814042959_1000M_V0001.dat";
    const std::string l2_swci =
        "FY4B-_AGRI--_N_REGC_1050E_L2-_SWCI_MULT_GLL_20260814024500_20260814025959_1000M_V0001.dat";

    FY4ImageProductInfo info;
    bool passed = expect(parse_fy4_image_product_info(l1_fdi, info), "L1 FDI filename should parse") &&
                  expect(info.satellite == "FY4B", "satellite padding should be removed") &&
                  expect(info.instrument == "AGRI", "instrument padding should be removed") &&
                  expect(info.region == "REGC", "region should be retained") &&
                  expect(info.channel == "C002", "channel should be retained") &&
                  expect(info.start_timestamp == "20260814041500", "start time should be retained") &&
                  expect(info.is_l1_fdi_channel(), "L1 FDI channel should be productized");

    FY4ImageProductInfo l2_info;
    passed = expect(parse_fy4_image_product_info(l2_swci, l2_info), "L2 SWCI filename should parse") && passed;
    passed = expect(!l2_info.is_l1_fdi_channel(), "L2 SWCI composite must not be treated as an L1 channel") && passed;
    passed = expect(l2_info.is_l2_swci_mult(), "L2 SWCI MULT must be added as the MULT product layer") && passed;

    FY4ImageProductInfo non_mult_info;
    passed = expect(parse_fy4_image_product_info(
                        "FY4B-_AGRI--_N_REGC_1050E_L2-_SWCI_C002_GLL_20260814041500_20260814042959_1000M_V0001.dat",
                        non_mult_info),
                    "non-MULT L2 SWCI filename should parse") && passed;
    passed = expect(!non_mult_info.is_l2_swci_mult(), "only L2 SWCI MULT is an official composite layer") && passed;

    const std::string invalid_channel =
        "FY4B-_AGRI--_N_REGC_1050E_L1-_FDI-_MULT_GLL_20260814041500_20260814042959_1000M_V0001.dat";
    FY4ImageProductInfo invalid_info;
    passed = expect(parse_fy4_image_product_info(invalid_channel, invalid_info), "non-channel FDI filename should parse") && passed;
    passed = expect(!invalid_info.is_l1_fdi_channel(), "FDI MULT must not be productized as a channel") && passed;

    FY4ImageProductInfo evte_info;
    const std::string evte =
        "FY4C-_AGRI--_N_AREA_1050E_L2-_EVTE_SING_GLL_20260915000000_20260915001459_008KM_V0001.dat";
    const std::string evte_trailer("\x00\x00\x02\xA6\x00\x00\x02\xA6\x00\x00\x00", 11);
    passed = expect(parse_fy4_image_product_info(evte, evte_info), "FY4C EVTE filename should parse") && passed;
    passed = expect(is_fy4c_evte_rgb888_product(evte_info, evte_trailer),
                    "only the FY4C EVTE trailer and filename combination should select RGB888") && passed;

    FY4ImageProductInfo lfie_info;
    const std::string lfie =
        "FY4C-_AGRI--_N_REGX_1050E_L2-_LFIE_SING_GLL_20260915000000_20260915001459_010KM_MIV02.dat";
    const std::string png_trailer("\x00\x00\x2A\xEF\x00\x00\x2A\xEF\x70\x6E\x67", 11);
    passed = expect(parse_fy4_image_product_info(lfie, lfie_info), "FY4C LFIE filename should parse") && passed;
    passed = expect(!is_fy4c_evte_rgb888_product(lfie_info, png_trailer),
                    "FY4C LFIE must retain default container handling") && passed;

    struct ProductDataTypeCase
    {
        const char *filename;
        std::string trailer;
        FY4ProductDataType expected_type;
    };
    const ProductDataTypeCase product_type_cases[] = {
        {"FY4B-_AGRI--_N_DISK_1050E_L2-_FHS-_MULT_GLL_20260915000000_20260915001459_2000M_V0002.dat",
         std::string("\x00\x00\x0F\xFF\x00\x00\x0F\xFF\x4E\x43\x00", 11), FY4ProductDataType::NETCDF3},
        {"FY4B-_AGRI--_N_REGC_1050E_L1-_FDI-_C002_GLL_20260915000000_20260915001459_1000M_V0001.dat",
         std::string("\x0D\xAC\x25\x1C\x5D\xC0\x84\xD0\x4A\x50\x47", 11), FY4ProductDataType::JPEG},
        {"FY4B-_AGRI--_N_REGC_1050E_L2-_SWCI_MULT_GLL_20260915000000_20260915001459_1000M_V0001.dat",
         std::string("\x0D\xAC\x25\x1C\x5D\xC0\x84\xD0\x4A\x50\x47", 11), FY4ProductDataType::JPEG},
        {"FY4B-_AGRI--_N_REGX_1050E_L2-_CIX-_MULT_GLL_20260915000000_20260915001459_4000M_V0002.dat",
         std::string("\x00\x00\x07\xFF\x00\x00\x07\xFF\x70\x6E\x67", 11), FY4ProductDataType::PNG},
        {"FY4B-_AGRI--_N_REGX_1050E_L2-_QPE-_MULT_GLL_20260915000000_20260915001459_4000M_V0002.dat",
         std::string("\x00\x00\x07\xFF\x00\x00\x07\xFF\x70\x6E\x67", 11), FY4ProductDataType::PNG},
        {evte.c_str(), evte_trailer, FY4ProductDataType::RGB888},
        {lfie.c_str(), png_trailer, FY4ProductDataType::UNKNOWN},
    };
    for (const ProductDataTypeCase &product_case : product_type_cases)
    {
        FY4ImageProductInfo product_info;
        passed = expect(parse_fy4_image_product_info(product_case.filename, product_info),
                        "known product filename should parse") && passed;
        passed = expect(detect_fy4_product_data_type(product_info, product_case.trailer) == product_case.expected_type,
                        "known filename and trailer combination should select its data type") && passed;
    }

    std::string satellite;
    int channel = -1;
    std::string timestamp;
    passed = expect(parse_fy4_filename(l1_fdi, satellite, channel, timestamp), "legacy parser should parse L1 FDI") && passed;
    passed = expect(satellite == "FY4B" && channel == 2 && timestamp == "20260814041500",
                    "legacy parser should return normalized metadata") && passed;

    std::vector<uint8_t> dat_header(230, 0);
    dat_header[1] = 0;
    dat_header[2] = 16;
    dat_header[3] = 0x97;
    dat_header[6] = 0;
    dat_header[7] = 230;
    dat_header[13] = 0x5d;
    dat_header[14] = 0xfe;
    dat_header[15] = 0x10;
    dat_header[16] = 2;
    dat_header[17] = 0;
    dat_header[18] = 214;
    DATHeader parsed_dat_header;
    passed = expect(parse_dat_header(dat_header.data(), dat_header.size(), parsed_dat_header),
                    "complete LRIT/DAT header should parse") && passed;
    passed = expect(parsed_dat_header.total_header == 230 && parsed_dat_header.data_bits == 6159888,
                    "DAT header must retain the payload offset and effective bit length") && passed;

    std::vector<uint8_t> type4_header(230, 0);
    type4_header[1] = 0;
    type4_header[2] = 16;
    type4_header[6] = 0;
    type4_header[7] = 230;
    type4_header[16] = 2;
    type4_header[17] = 0;
    type4_header[18] = 51;
    type4_header[67] = 4;
    type4_header[68] = 0;
    type4_header[69] = 146;
    for (size_t i = 0; i < evte.size(); i++)
        type4_header[70 + i] = static_cast<uint8_t>(evte[i]);
    for (size_t i = 0; i < evte_trailer.size(); i++)
        type4_header[195 + i] = static_cast<uint8_t>(evte_trailer[i]);
    type4_header[213] = 7;
    type4_header[214] = 0;
    type4_header[215] = 17;
    DATHeader parsed_type4_header;
    passed = expect(parse_dat_header(type4_header.data(), type4_header.size(), parsed_type4_header),
                    "Type 4 DAT header should parse") && passed;
    passed = expect(parsed_type4_header.filename == evte &&
                        parsed_type4_header.container_trailer == evte_trailer,
                    "Type 4 parser must use the 125-byte filename field and exact 11-byte trailer") && passed;

    std::vector<uint8_t> padded_hdf5(769992, 0x06);
    const size_t expected_hdf5_bytes = 769986;
    size_t padded_hdf5_len = padded_hdf5.size();
    trim_to_bits(padded_hdf5.data(), &padded_hdf5_len, 6159888);
    passed = expect(padded_hdf5_len == expected_hdf5_bytes,
                    "HDF5 output must exclude DES padding bytes") && passed;

    const uint8_t png_signature[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    size_t png_offset = 0;
    const ContainerSignature *png_container = detect_container(png_signature, sizeof(png_signature), &png_offset);
    passed = expect(png_container != nullptr && std::string(png_container->name) == "PNG" &&
                        std::string(png_container->extension) == ".png" && png_container->is_image && png_offset == 0,
                    "PNG signature should be detected as an image container") && passed;

    return passed ? 0 : 1;
}
