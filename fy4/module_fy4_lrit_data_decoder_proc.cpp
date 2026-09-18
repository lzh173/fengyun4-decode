#include "module_fy4_lrit_data_decoder.h"
#include "logger.h"
#include "lrit_header.h"
#include <fstream>
#include <algorithm>
#include "common/image/jpeg_utils.h"
#include "imgui/imgui_image.h"
#include "common/image/j2k_utils.h"
#include <filesystem>
#include "common/image/io.h"
#include <csetjmp>
#include <climits>

extern "C"
{
#include "libs/jpeg/jpeglib.h"
}

#ifdef const
#undef const
#endif

namespace fy4
{
    namespace lrit
    {
        namespace
        {
            struct FY4JPEGErrorManager
            {
                jpeg_error_mgr base;
                jmp_buf jump_buffer;
            };

            void fy4_jpeg_error_exit(j_common_ptr cinfo)
            {
                longjmp(reinterpret_cast<FY4JPEGErrorManager *>(cinfo->err)->jump_buffer, 1);
            }
        }

        image::Image FY4LRITDataDecoderModule::decodeL1FDIJPEG(const uint8_t *data, size_t length)
        {
            image::Image img;
            if (data == nullptr || length == 0 || length > ULONG_MAX)
                return img;

            jpeg_decompress_struct cinfo = {};
            FY4JPEGErrorManager error_manager = {};
            cinfo.err = jpeg_std_error(&error_manager.base);
            error_manager.base.error_exit = fy4_jpeg_error_exit;

            bool decoder_created = false;
            if (setjmp(error_manager.jump_buffer))
            {
                if (decoder_created)
                    jpeg_destroy_decompress(&cinfo);
                return image::Image();
            }

            jpeg_create_decompress(&cinfo);
            decoder_created = true;
            jpeg_mem__src(&cinfo, const_cast<unsigned char *>(data), static_cast<unsigned long>(length));
            jpeg_read_header(&cinfo, TRUE);
            cinfo.out_color_space = JCS_GRAYSCALE;
            jpeg_start_decompress(&cinfo);

            img.init(8, cinfo.output_width, cinfo.output_height, 1);
            auto *pixels = static_cast<uint8_t *>(img.raw_data());
            while (cinfo.output_scanline < cinfo.output_height)
            {
                JSAMPROW row = pixels + static_cast<size_t>(cinfo.output_scanline) * cinfo.output_width;
                jpeg_read_scanlines(&cinfo, &row, 1);
            }

            jpeg_finish_decompress(&cinfo);
            jpeg_destroy_decompress(&cinfo);
            return img;
        }

        image::Image FY4LRITDataDecoderModule::decodeL2MULTJPEG(const uint8_t *data, size_t length)
        {
            image::Image img;
            if (data == nullptr || length == 0 || length > ULONG_MAX)
                return img;

            jpeg_decompress_struct cinfo = {};
            FY4JPEGErrorManager error_manager = {};
            cinfo.err = jpeg_std_error(&error_manager.base);
            error_manager.base.error_exit = fy4_jpeg_error_exit;

            bool decoder_created = false;
            if (setjmp(error_manager.jump_buffer))
            {
                if (decoder_created)
                    jpeg_destroy_decompress(&cinfo);
                return image::Image();
            }

            jpeg_create_decompress(&cinfo);
            decoder_created = true;
            jpeg_mem__src(&cinfo, const_cast<unsigned char *>(data), static_cast<unsigned long>(length));
            jpeg_read_header(&cinfo, TRUE);
            cinfo.out_color_space = JCS_RGB;
            jpeg_start_decompress(&cinfo);

            if (cinfo.output_components != 3)
            {
                jpeg_destroy_decompress(&cinfo);
                return image::Image();
            }

            img.init(8, cinfo.output_width, cinfo.output_height, 3);
            std::vector<uint8_t> row(static_cast<size_t>(cinfo.output_width) * cinfo.output_components);
            while (cinfo.output_scanline < cinfo.output_height)
            {
                const size_t y = cinfo.output_scanline;
                JSAMPROW row_ptr = row.data();
                jpeg_read_scanlines(&cinfo, &row_ptr, 1);
                for (size_t x = 0; x < cinfo.output_width; x++)
                {
                    img.set(0, x, y, row[x * 3]);
                    img.set(1, x, y, row[x * 3 + 1]);
                    img.set(2, x, y, row[x * 3 + 2]);
                }
            }

            jpeg_finish_decompress(&cinfo);
            jpeg_destroy_decompress(&cinfo);
            return img;
        }

        image::Image FY4LRITDataDecoderModule::decodePNG(const uint8_t *data, size_t length)
        {
            image::Image img;
            if (data == nullptr || length == 0 || length > static_cast<size_t>(INT_MAX))
                return img;

            image::load_img(img, const_cast<uint8_t *>(data), static_cast<int>(length));
            return img;
        }

        image::Image FY4LRITDataDecoderModule::decodeFY4CRGB888(const uint8_t *data, size_t length)
        {
            constexpr int width = 1500;
            constexpr int height = 900;
            constexpr size_t expected_length = static_cast<size_t>(width) * height * 3;
            image::Image img;
            if (data == nullptr || length != expected_length)
                return img;

            img.init(8, width, height, 3);
            for (size_t pixel = 0; pixel < static_cast<size_t>(width) * height; pixel++)
            {
                const size_t source = pixel * 3;
                const size_t x = pixel % width;
                const size_t y = pixel / width;
                img.set(0, x, y, data[source]);
                img.set(1, x, y, data[source + 1]);
                img.set(2, x, y, data[source + 2]);
            }
            return img;
        }

        bool FY4LRITDataDecoderModule::saveL1FDIProduct(const std::string &filename, image::Image img)
        {
            FY4ImageProductInfo info;
            if (!parse_fy4_image_product_info(filename, info) || !info.is_l1_fdi_channel())
                return false;

            if (img.raw_data() == nullptr || img.width() == 0 || img.height() == 0 || img.channels() == 0)
            {
                logger->warn("Cannot productize invalid L1 FDI image: %s", filename.c_str());
                return false;
            }

            std::tm scan_timestamp = {};
            if (strptime(info.start_timestamp.c_str(), "%Y%m%d%H%M%S", &scan_timestamp) == nullptr)
            {
                logger->warn("Could not parse FY-4 L1 FDI timestamp: %s", info.start_timestamp.c_str());
                return false;
            }

            const time_t timestamp = timegm(&scan_timestamp);
            try
            {
                productizer.saveImage(img, img.depth(), directory + "/IMAGES", info.satellite, info.satellite,
                                      info.channel, timestamp, info.region);
                return true;
            }
            catch (const std::exception &e)
            {
                logger->error("Could not create product.cbor for L1 FDI %s: %s", filename.c_str(), e.what());
            }
            catch (...)
            {
                logger->error("Could not create product.cbor for L1 FDI %s: unknown error", filename.c_str());
            }

            return false;
        }

        bool FY4LRITDataDecoderModule::saveL2MULTProduct(const std::string &filename, image::Image img)
        {
            FY4ImageProductInfo info;
            if (!parse_fy4_image_product_info(filename, info) || !info.is_l2_swci_mult())
                return false;

            if (img.raw_data() == nullptr || img.width() == 0 || img.height() == 0 || img.channels() != 3)
            {
                logger->warn("Cannot productize invalid L2 SWCI MULT image: %s", filename.c_str());
                return false;
            }

            std::tm scan_timestamp = {};
            if (strptime(info.start_timestamp.c_str(), "%Y%m%d%H%M%S", &scan_timestamp) == nullptr)
            {
                logger->warn("Could not parse FY-4 L2 SWCI MULT timestamp: %s", info.start_timestamp.c_str());
                return false;
            }

            try
            {
                productizer.saveImage(img, img.depth(), directory + "/IMAGES", info.satellite, info.satellite,
                                      info.channel, timegm(&scan_timestamp), info.region);
                return true;
            }
            catch (const std::exception &e)
            {
                logger->error("Could not create product.cbor for L2 SWCI MULT %s: %s", filename.c_str(), e.what());
            }
            catch (...)
            {
                logger->error("Could not create product.cbor for L2 SWCI MULT %s: unknown error", filename.c_str());
            }

            return false;
        }

        std::string FY4LRITDataDecoderModule::getHRITImageFilename(std::tm *timeReadable, std::string sat_name, int channel)
        {
            std::string utc_filename = sat_name + "_" + std::to_string(channel) + "_" +
                                       std::to_string(timeReadable->tm_year + 1900) +
                                       (timeReadable->tm_mon + 1 > 9 ? std::to_string(timeReadable->tm_mon + 1) : "0" + std::to_string(timeReadable->tm_mon + 1)) +
                                       (timeReadable->tm_mday > 9 ? std::to_string(timeReadable->tm_mday) : "0" + std::to_string(timeReadable->tm_mday)) + "T" +
                                       (timeReadable->tm_hour > 9 ? std::to_string(timeReadable->tm_hour) : "0" + std::to_string(timeReadable->tm_hour)) +
                                       (timeReadable->tm_min > 9 ? std::to_string(timeReadable->tm_min) : "0" + std::to_string(timeReadable->tm_min)) +
                                       (timeReadable->tm_sec > 9 ? std::to_string(timeReadable->tm_sec) : "0" + std::to_string(timeReadable->tm_sec)) + "Z";
            return utc_filename;
        }

        void FY4LRITDataDecoderModule::recordReceivedFile(const std::string &filename,
                                                           const std::string &container_type)
        {
            DecryptedFileInfo info;
            info.container_type = container_type;
            info.filename = filename;

            auto parts = splitString(filename, '_');
            if (parts.size() >= 12)
            {
                info.sat_name = parts[0];
                if (!info.sat_name.empty() && info.sat_name.back() == '-')
                    info.sat_name.pop_back();

                info.instrument = parts[1];
                info.instrument.erase(std::remove(info.instrument.begin(), info.instrument.end(), '-'),
                                      info.instrument.end());

                info.region = parts[3];
                info.level = parts[5];
                if (!info.level.empty() && info.level.back() == '-')
                    info.level.pop_back();

                info.channel = parts[7];
                info.timestamp = parts[9];
                if (info.timestamp.size() >= 14)
                    info.timestamp = info.timestamp.substr(0, 14);

                info.resolution = parts[11];
            }
            else
            {
                info.sat_name = make_output_stem(filename);
            }

            std::lock_guard<std::mutex> lock(saved_files_mutex);
            saved_files_info.push_back(std::move(info));
        }

        void FY4LRITDataDecoderModule::processLRITFile(::lrit::LRITFile &file)
        {
            std::string current_filename = file.filename;

            ::lrit::PrimaryHeader primary_header = file.getHeader<::lrit::PrimaryHeader>();
            uint64_t declared_payload_bytes = 0;

            if (file.custom_flags[IS_ENCRYPTED])
            {
                // Save encrypted DAT if requested (regardless of decryption result)
                if (save_encrypted_dat)
                {
                    if (!std::filesystem::exists(directory + "/LRIT_ENCRYPTED"))
                        std::filesystem::create_directory(directory + "/LRIT_ENCRYPTED");

                    logger->info("Saving encrypted: " + directory + "/LRIT_ENCRYPTED/" + file.filename + "...");
                    std::ofstream fileo(directory + "/LRIT_ENCRYPTED/" + file.filename, std::ios::binary);
                    fileo.write((char *)file.lrit_data.data(), file.lrit_data.size());
                    fileo.close();
                }

                int key_index = file.custom_flags.count(KEY_INDEX) ? file.custom_flags[KEY_INDEX] : -1;

                bool decrypted_ok = false;
                DATHeader dat_hdr;
                bool has_dat = false;
                if (key_index >= 0)
                {
                    auto it = decryption_keys.find(key_index);
                    if (it != decryption_keys.end())
                    {
                        logger->info("Decrypting LRIT file %s with key #%d...",
                                     file.filename.c_str(), key_index);

                        size_t header_len = primary_header.total_header_length;
                        if (header_len < file.lrit_data.size())
                        {
                            size_t payload_len = file.lrit_data.size() - header_len;
                            uint8_t *payload = file.lrit_data.data() + header_len;

                            // The DAT primary header is the LRIT primary header at the
                            // beginning of the complete file, not the encrypted payload.
                            has_dat = parse_dat_header(file.lrit_data.data(),
                                                       file.lrit_data.size(), dat_hdr);

                            if (has_dat && dat_hdr.is_encrypted() &&
                                dat_hdr.total_header >= header_len &&
                                dat_hdr.total_header < file.lrit_data.size())
                            {
                                size_t container_enc_offset = dat_hdr.total_header;
                                size_t container_enc_len = file.lrit_data.size() - container_enc_offset;

                                logger->info("DAT: total_header=%u, key=%d, data_bits=%llu, filename='%s'",
                                             dat_hdr.total_header, dat_hdr.key_number,
                                             (unsigned long long)dat_hdr.data_bits,
                                             dat_hdr.filename.c_str());

                                size_t dec_len = 0;
                                uint8_t *dec = des_ecb_decrypt(
                                    file.lrit_data.data() + container_enc_offset,
                                    container_enc_len, it->second.data(), &dec_len);

                                if (dec)
                                {
                                    trim_to_bits(dec, &dec_len, dat_hdr.data_bits);
                                    declared_payload_bytes = (dat_hdr.data_bits + 7) / 8;

                                    file.lrit_data.erase(file.lrit_data.begin() + header_len,
                                                         file.lrit_data.end());
                                    file.lrit_data.insert(file.lrit_data.end(), dec, dec + dec_len);
                                    delete[] dec;

                                    if (!dat_hdr.filename.empty())
                                        file.filename = dat_hdr.filename;

                                    file.custom_flags[IS_ENCRYPTED] = false;
                                    decrypted_ok = true;

                                    logger->info("Decryption OK, %zu bytes", dec_len);
                                }
                                else
                                {
                                    logger->error("DES decryption failed for %s", file.filename.c_str());
                                }
                            }
                            else
                            {
                                logger->debug("DAT header parse failed, trying raw ECB decrypt");

                                size_t dec_len = 0;
                                uint8_t *dec = des_ecb_decrypt(payload, payload_len,
                                                               it->second.data(), &dec_len);
                                if (dec)
                                {
                                    file.lrit_data.erase(file.lrit_data.begin() + header_len,
                                                         file.lrit_data.end());
                                    file.lrit_data.insert(file.lrit_data.end(), dec, dec + dec_len);
                                    delete[] dec;

                                    file.custom_flags[IS_ENCRYPTED] = false;
                                    decrypted_ok = true;

                                    logger->info("Raw ECB decryption OK, %zu bytes", dec_len);
                                }
                                else
                                {
                                    logger->error("DES decryption failed for %s", file.filename.c_str());
                                }
                            }

                            if (decrypted_ok)
                            {
                                size_t payload_offset = header_len;
                                size_t payload_len = file.lrit_data.size() - header_len;

                                FY4ImageProductInfo product_info;
                                FY4ProductDataType product_data_type = FY4ProductDataType::UNKNOWN;
                                if (has_dat && parse_fy4_image_product_info(file.filename, product_info))
                                    product_data_type = detect_fy4_product_data_type(product_info, dat_hdr.container_trailer);

                                if (product_data_type == FY4ProductDataType::RGB888)
                                {
                                    image::Image decoded_image = decodeFY4CRGB888(
                                        file.lrit_data.data() + payload_offset, payload_len);
                                    if (decoded_image.raw_data() != nullptr)
                                    {
                                        if (!std::filesystem::exists(directory + "/IMAGES"))
                                            std::filesystem::create_directory(directory + "/IMAGES");

                                        const std::string image_id = make_output_stem(file.filename);
                                        const std::string out_path = directory + "/IMAGES/" + image_id + ".png";
                                        image::save_img(decoded_image, out_path);
                                        logger->info("FY4C EVTE RGB888 image saved: %s", out_path.c_str());
                                        recordReceivedFile(file.filename, "RGB888");
                                        return;
                                    }

                                    logger->warn("FY4C EVTE RGB888 payload has %zu bytes; expected 4050000, trying container detection",
                                                 payload_len);
                                }

                                size_t sig_off = 0;
                                const ContainerSignature *sig = detect_container(
                                    file.lrit_data.data() + payload_offset,
                                    payload_len, &sig_off);

                                if (sig)
                                {
                                    if ((product_data_type == FY4ProductDataType::NETCDF3 &&
                                         std::string(sig->name) != "NetCDF3") ||
                                        (product_data_type == FY4ProductDataType::JPEG &&
                                         std::string(sig->name) != "JPEG") ||
                                        (product_data_type == FY4ProductDataType::PNG &&
                                         std::string(sig->name) != "PNG"))
                                        logger->warn("DAT trailer product type does not match detected %s container", sig->name);

                                    if (sig->is_image)
                                    {
                                        logger->info("Decrypted payload is %s at offset %zu",
                                                     sig->name, sig_off);

                                        if (sig_off > 0)
                                        {
                                            file.lrit_data.erase(file.lrit_data.begin() + header_len,
                                                                 file.lrit_data.begin() + header_len + sig_off);
                                        }

                                        const bool is_png = sig->name == std::string("PNG");
                                        uint8_t *image_data = &file.lrit_data[header_len];
                                        size_t image_len = file.lrit_data.size() - header_len;

                                        if (!std::filesystem::exists(directory + "/IMAGES"))
                                            std::filesystem::create_directory(directory + "/IMAGES");

                                        if (!productize_containers)
                                        {
                                            const std::string raw_path = directory + "/IMAGES/" +
                                                                         make_output_stem(file.filename) +
                                                                         sig->extension;
                                            std::ofstream raw_file(raw_path, std::ios::binary);
                                            raw_file.write((char *)image_data, image_len);
                                            raw_file.close();
                                            logger->info("%s saved raw: %s (%zu bytes)",
                                                         sig->name, raw_path.c_str(), image_len);
                                            recordReceivedFile(file.filename, sig->name);
                                            return;
                                        }

                                        const bool has_product_info = parse_fy4_image_product_info(file.filename, product_info);
                                        const bool is_l1_fdi = has_product_info &&
                                                               product_info.is_l1_fdi_channel();
                                        const bool is_l2_mult = has_product_info && product_info.is_l2_swci_mult();
                                        image::Image decoded_image;
                                        if (is_png)
                                            decoded_image = decodePNG(image_data, image_len);
                                        else if (is_l1_fdi)
                                            decoded_image = decodeL1FDIJPEG(image_data, image_len);
                                        else if (is_l2_mult)
                                            decoded_image = decodeL2MULTJPEG(image_data, image_len);

                                        if (is_l1_fdi && saveL1FDIProduct(file.filename, decoded_image))
                                        {
                                            logger->info("L1 FDI JPEG added to image product: %s", file.filename.c_str());
                                        }
                                        else if (is_l2_mult && saveL2MULTProduct(file.filename, decoded_image))
                                        {
                                            logger->info("L2 SWCI MULT JPEG added to image product: %s", file.filename.c_str());
                                        }
                                        else
                                        {
                                            std::string image_id = make_output_stem(file.filename);
                                            const std::string output_extension = is_png ? ".png" : ".jpg";
                                            std::string out_path = directory + "/IMAGES/" + image_id + output_extension;

                                            std::ofstream outfile(out_path, std::ios::binary);
                                            outfile.write((char *)image_data, image_len);
                                            outfile.close();
                                            logger->info("%s saved: %s (%zu bytes)", sig->name, out_path.c_str(), image_len);

                                            if (declared_payload_bytes != 0)
                                            {
                                                if (image_len == declared_payload_bytes)
                                                    logger->info("DAT payload size verified: %zu bytes", image_len);
                                                else
                                                    logger->warn("DAT payload size mismatch: declared %llu bytes, wrote %zu bytes (difference %lld)",
                                                                 (unsigned long long)declared_payload_bytes, image_len,
                                                                 (long long)image_len - (long long)declared_payload_bytes);
                                            }
                                        }

                                        recordReceivedFile(file.filename, sig->name);

                                        return;
                                    }
                                    else
                                    {
                                        std::string lrit_dir = directory + "/LRIT";
                                        if (!std::filesystem::exists(lrit_dir))
                                            std::filesystem::create_directory(lrit_dir);

                                        std::string out_name = file.filename;
                                        size_t dot = out_name.rfind('.');
                                        if (dot != std::string::npos)
                                            out_name = out_name.substr(0, dot);
                                        out_name += sig->extension;

                                        std::string out_path = lrit_dir + "/" + out_name;
                                        std::ofstream outfile(out_path, std::ios::binary);
                                        outfile.write((char *)(file.lrit_data.data() + payload_offset + sig_off),
                                                      payload_len - sig_off);
                                        outfile.close();

                                        logger->info("Container saved: %s (%s)", out_path.c_str(), sig->name);
                                        size_t written_len = payload_len - sig_off;
                                        if (declared_payload_bytes != 0)
                                        {
                                            if (written_len == declared_payload_bytes)
                                                logger->info("DAT payload size verified: %zu bytes", written_len);
                                            else
                                                logger->warn("DAT payload size mismatch: declared %llu bytes, wrote %zu bytes (difference %lld)",
                                                             (unsigned long long)declared_payload_bytes, written_len,
                                                             (long long)written_len - (long long)declared_payload_bytes);
                                        }
                                        recordReceivedFile(file.filename, sig->name);
                                        return;
                                    }
                                }
                                else
                                {
                                    logger->warn("No known container signature in decrypted LRIT payload");
                                }
                            }
                        }
                        else
                        {
                            logger->warn("Empty payload in encrypted LRIT file %s",
                                         file.filename.c_str());
                        }
                    }
                    else
                    {
                        logger->debug("Key #%d not available for %s",
                                      key_index, file.filename.c_str());
                    }
                }

                if (!decrypted_ok)
                {
                    // Fallback: if save_encrypted_dat is OFF, save to LRIT_ENCRYPTED anyway for safety
                    if (!save_encrypted_dat)
                    {
                        if (!std::filesystem::exists(directory + "/LRIT_ENCRYPTED"))
                            std::filesystem::create_directory(directory + "/LRIT_ENCRYPTED");

                        logger->info("Writing encrypted file " + directory + "/LRIT_ENCRYPTED/" + file.filename + "...");

                        std::ofstream fileo(directory + "/LRIT_ENCRYPTED/" + file.filename, std::ios::binary);
                        fileo.write((char *)file.lrit_data.data(), file.lrit_data.size());
                        fileo.close();
                    }
                }
            }

            if (!file.custom_flags[IS_ENCRYPTED])
            {
                if (primary_header.file_type_code == 0 && file.hasHeader<ImageInformationRecord>())
                {
                    std::vector<std::string> header_parts = splitString(current_filename, '_');

                    ImageInformationRecord image_structure_record = file.getHeader<ImageInformationRecord>();

                    if (file.custom_flags.count(JPG_COMPRESSED) && file.custom_flags[JPG_COMPRESSED])
                    {
                        logger->info("Decompressing JPEG...");

                        uint8_t *jpeg_data = &file.lrit_data[primary_header.total_header_length];
                        size_t jpeg_len = file.lrit_data.size() - primary_header.total_header_length;

                        image::Image img = image::decompress_jpeg(jpeg_data, jpeg_len);
                        if (img.depth() != 8)
                            img = img.to8bits();

                        logger->info("JPEG decompressed: %dx%d", img.width(), img.height());

                        file.lrit_data.erase(file.lrit_data.begin() + primary_header.total_header_length, file.lrit_data.end());
                        file.lrit_data.insert(file.lrit_data.end(), (uint8_t *)img.raw_data(), (uint8_t *)img.raw_data() + img.height() * img.width());
                    }
                    else
                    {
                        logger->info("Decompressing J2K...");

                        int offset = 0;
                        {
                            uint8_t shifter[4] = {0, 0, 0, 0};
                            for (int i = primary_header.total_header_length; i < (int)file.lrit_data.size(); i++)
                            {
                                shifter[0] = shifter[1];
                                shifter[1] = shifter[2];
                                shifter[2] = shifter[3];
                                shifter[3] = file.lrit_data[i];

                                if (shifter[0] == 0xFF && shifter[1] == 0x4F && shifter[2] == 0xFF && shifter[3] == 0x51)
                                {
                                    offset = i - primary_header.total_header_length - 3;
                                    break;
                                }
                            }
                        }

                        image::Image img2 = image::decompress_j2k_openjp2(&file.lrit_data[primary_header.total_header_length + offset],
                                                                          file.lrit_data.size() - primary_header.total_header_length - offset);

                        int max_val = 0;
                        for (int i = 0; i < (int)img2.size(); i++)
                            if (img2.get(i) > max_val)
                                max_val = img2.get(i);

                        if (img2.depth() != 8)
                            img2 = img2.to8bits();
                        image::Image img = img2;
                        if (max_val == 255)
                        {
                            for (int i = 0; i < (int)img.size(); i++)
                            {
                                int v = img2.get(i) << 4;
                                if (v > 255)
                                    v = 255;
                                img.set(i, v);
                            }
                        }
                        else
                        {
                            for (int i = 0; i < (int)img.size(); i++)
                            {
                                int v = img2.get(i) >> 4;
                                if (v > 255)
                                    v = 255;
                                img.set(i, v);
                            }
                        }

                        if (img.width() < image_structure_record.columns_count || img.height() < image_structure_record.lines_count)
                            img.init(8, image_structure_record.columns_count, image_structure_record.lines_count, 1);

                        if (img.depth() != 8)
                            logger->error("ELEKTRO xRIT JPEG Depth should be 8!");

                        file.lrit_data.erase(file.lrit_data.begin() + primary_header.total_header_length, file.lrit_data.end());
                        file.lrit_data.insert(file.lrit_data.end(), (uint8_t *)img.raw_data(), (uint8_t *)img.raw_data() + img.height() * img.width());
                    }

                    if (!std::filesystem::exists(directory + "/IMAGES"))
                        std::filesystem::create_directory(directory + "/IMAGES");

                    int channel = image_structure_record.channel_number;

                    std::string timestamp = header_parts[10];
                    std::tm scanTimestamp;
                    strptime(timestamp.c_str(), "%Y%m%d%H%M", &scanTimestamp);
                    scanTimestamp.tm_sec = 0;

                    std::string orig_filename = current_filename;
                    std::string image_id = getHRITImageFilename(&scanTimestamp, image_structure_record.satellite_name.substr(0, 4), channel);

                    if (header_parts[3] == "DISK")
                    {
                        if (all_wip_images.count(channel) == 0)
                            all_wip_images.insert({channel, std::make_unique<wip_images>()});

                        std::unique_ptr<wip_images> &wip_img = all_wip_images[channel];

                        if (segmentedDecoders.count(channel) <= 0)
                        {
                            segmentedDecoders.insert(std::pair<int, SegmentedLRITImageDecoder>(channel, SegmentedLRITImageDecoder()));
                            wip_img->imageStatus = IDLE;
                            wip_img->img_height = 0;
                            wip_img->img_width = 0;
                        }

                        wip_img->imageStatus = RECEIVING;

                        SegmentedLRITImageDecoder &segmentedDecoder = segmentedDecoders[channel];

                        if (segmentedDecoder.image_id != image_id)
                        {
                            if (segmentedDecoder.image_id != "")
                            {
                                current_filename = image_id;

                                wip_img->imageStatus = SAVING;
                                image::save_img(segmentedDecoder.image, directory + "/IMAGES/" + current_filename);
                                wip_img->imageStatus = RECEIVING;
                            }

                            segmentedDecoder = SegmentedLRITImageDecoder(image_structure_record.total_segment_count,
                                                                         image_structure_record.columns_count,
                                                                         image_structure_record.lines_count,
                                                                         image_id);
                        }

                        image::Image image(&file.lrit_data[primary_header.total_header_length], 8, image_structure_record.columns_count, image_structure_record.lines_count, 1);
                        segmentedDecoder.pushSegment(image, image_structure_record.current_segment_number - 1, image_structure_record.lines_count);

                        if (wip_img->textureID > 0)
                        {
                            wip_img->img_height = 1000;
                            wip_img->img_width = 1000;
                            image::Image imageScaled = segmentedDecoder.image;
                            imageScaled.resize(wip_img->img_width, wip_img->img_height);
                            image::image_to_rgba(imageScaled, wip_img->textureBuffer);
                            wip_img->hasToUpdate = true;
                        }

                        if (segmentedDecoder.isComplete())
                        {
                            current_filename = image_id;

                            wip_img->imageStatus = SAVING;
                            image::save_img(segmentedDecoder.image, directory + "/IMAGES/" + current_filename);
                            segmentedDecoder = SegmentedLRITImageDecoder();
                            wip_img->imageStatus = IDLE;
                        }
                    }
                    else
                    {
                        std::string img_type = header_parts[3] + "_" + std::to_string(image_structure_record.current_segment_pos);

                        if (!std::filesystem::exists(directory + "/IMAGES/" + img_type))
                            std::filesystem::create_directory(directory + "/IMAGES/" + img_type);

                        image::Image image(&file.lrit_data[primary_header.total_header_length], 8, image_structure_record.columns_count, image_structure_record.lines_count, 1);
                        image::save_img(image, directory + "/IMAGES/" + img_type + "/" + image_id);
                    }
                }
                else
                {
                    // Strip LRIT header: the saved file should contain only the payload,
                    // not the LRIT framing header (which is only meaningful to the demuxer)
                    size_t payload_off = primary_header.total_header_length;
                    if (payload_off > 0 && payload_off < file.lrit_data.size())
                    {
                        size_t payload_len = file.lrit_data.size() - payload_off;

                        if (!std::filesystem::exists(directory + "/LRIT"))
                            std::filesystem::create_directory(directory + "/LRIT");

                        std::string out_name = file.filename;
                        size_t dot = out_name.rfind('.');
                        if (dot != std::string::npos)
                            out_name = out_name.substr(0, dot);

                        logger->info("Writing file " + directory + "/LRIT/" + out_name + "...");

                        std::ofstream fileo(directory + "/LRIT/" + out_name, std::ios::binary);
                        fileo.write((char *)file.lrit_data.data() + payload_off, payload_len);
                        fileo.close();
                    }
                    else
                    {
                        logger->warn("Invalid header length for file %s, skipping", file.filename.c_str());
                    }
                }
            }
        }
    } // namespace lrit
} // namespace fy4
