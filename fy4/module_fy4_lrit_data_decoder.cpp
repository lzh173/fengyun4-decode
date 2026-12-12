#include "module_fy4_lrit_data_decoder.h"
#include <fstream>
#include <algorithm>
#include <cctype>
#include "logger.h"
#include <filesystem>
#include "imgui/imgui.h"
#include "imgui/imgui_image.h"
#include "common/utils.h"
#include "common/lrit/lrit_demux.h"
#include "lrit_header.h"
#include "resources.h"
#include "common/image/io.h"
#include "common/image/jpeg_utils.h"

namespace fy4
{
    namespace lrit
    {
        FY4LRITDataDecoderModule::FY4LRITDataDecoderModule(std::string input_file, std::string output_file_hint, nlohmann::json parameters) : ProcessingModule(input_file, output_file_hint, parameters),
                                                                                                                                                     productizer("fy4_agri", false, d_output_file_hint.substr(0, d_output_file_hint.rfind('/')))
        {
            loadDecryptionKeys();

            // Read module parameters
            if (parameters.contains("save_encrypted_dat"))
                save_encrypted_dat = parameters["save_encrypted_dat"].get<bool>();
            if (parameters.contains("save_raw_cadu"))
                save_raw_cadu = parameters["save_raw_cadu"].get<bool>();
            if (parameters.contains("productize_containers"))
                productize_containers = parameters["productize_containers"].get<bool>();
        }

        std::vector<ModuleDataType> FY4LRITDataDecoderModule::getInputTypes()
        {
            return {DATA_FILE, DATA_STREAM};
        }

        std::vector<ModuleDataType> FY4LRITDataDecoderModule::getOutputTypes()
        {
            return {DATA_FILE};
        }

        FY4LRITDataDecoderModule::~FY4LRITDataDecoderModule()
        {
        }

        void FY4LRITDataDecoderModule::loadDecryptionKeys()
        {
            if (resources::resourceExists("fy4/key.txt"))
            {
                std::string key_path = resources::getResourcePath("fy4/key.txt");
                int n = load_keys(key_path, decryption_keys);
                if (n > 0)
                    logger->info("Loaded %d decryption key(s) from %s", n, key_path.c_str());
                else
                    logger->warn("No valid decryption keys found in %s", key_path.c_str());
            }
            else
            {
                logger->warn("Decryption keys file not found (fy4/key.txt). Encrypted data will be saved as-is.");
            }
        }

        void FY4LRITDataDecoderModule::process()
        {
            logger->warn("All credits for decoding FengYun-4B encrypted LRIT files goes to lzh173 NBK888 and yzymc. ");
            std::ifstream data_in;

            if (input_data_type == DATA_FILE)
                filesize = getFilesize(d_input_file);
            else
                filesize = 0;
            if (input_data_type == DATA_FILE)
                data_in = std::ifstream(d_input_file, std::ios::binary);

            std::string directory = d_output_file_hint.substr(0, d_output_file_hint.rfind('/'));

            if (!std::filesystem::exists(directory))
                std::filesystem::create_directory(directory);

            this->directory = directory;

            logger->info("Using input frames " + d_input_file);
            logger->info("Decoding to " + directory);

            time_t lastTime = 0;

            uint8_t cadu[1024];

            {
                std::string input_lower = d_input_file;
                std::transform(input_lower.begin(), input_lower.end(),
                               input_lower.begin(), [](unsigned char c) { return std::tolower(c); });

                bool is_dat_file = (input_lower.size() >= 4 &&
                                    input_lower.substr(input_lower.size() - 4) == ".dat");

                if (!is_dat_file && input_data_type == DATA_FILE)
                {
                    std::ifstream test_in(d_input_file, std::ios::binary);
                    if (test_in.is_open())
                    {
                        uint8_t hdr[16] = {};
                        test_in.read((char *)hdr, 16);
                        uint32_t total_hdr = ((uint32_t)hdr[4] << 24) |
                                             ((uint32_t)hdr[5] << 16) |
                                             ((uint32_t)hdr[6] << 8)  | hdr[7];
                        if (hdr[0] == 0x00 && total_hdr > 16 && total_hdr < 100000)
                            is_dat_file = true;
                    }
                }

                if (is_dat_file)
                {
                    processDATFile();
                    return;
                }
            }

            logger->info("Demultiplexing and deframing...");

            // Open raw CADU output if requested (realtime, all frames)
            if (save_raw_cadu)
            {
                std::string cadu_path = directory + "/raw_cadu.bin";
                raw_cadu_out.open(cadu_path, std::ios::binary);
                logger->info("Raw CADU output: %s", cadu_path.c_str());
            }

            // Note: save_encrypted_dat saves every encrypted LRIT file to LRIT_ENCRYPTED/
            // with its original filename (handled in processLRITFile)

            ::lrit::LRITDemux lrit_demux(1012, false);

            lrit_demux.onParseHeader =
                [this](::lrit::LRITFile &file) -> void
            {
                ::lrit::PrimaryHeader primary_header = file.getHeader<::lrit::PrimaryHeader>();
                const uint64_t data_bytes = (primary_header.data_field_length + 7) / 8;
                ReceivingFileInfo progress_info;
                progress_info.filename = file.filename.empty() ? "Receiving LRIT file" : file.filename;
                progress_info.received_bytes = file.lrit_data.size();
                progress_info.total_bytes = primary_header.total_header_length + data_bytes;

                std::lock_guard<std::mutex> lock(receiving_files_mutex);
                receiving_files[reinterpret_cast<uintptr_t>(&file)] = std::move(progress_info);

                if (file.hasHeader<ImageInformationRecord>())
                {
                    ImageInformationRecord image_structure_record = file.getHeader<ImageInformationRecord>();
                    logger->debug("This is image data. Size " + std::to_string(image_structure_record.columns_count) + "x" + std::to_string(image_structure_record.lines_count));
                }

                if (file.hasHeader<KeyHeader>())
                {
                    KeyHeader key_header = file.getHeader<KeyHeader>();
                    if (key_header.key != 0)
                    {
                        logger->debug("This is encrypted!");
                        file.custom_flags.insert_or_assign(IS_ENCRYPTED, true);
                        file.custom_flags.insert_or_assign(KEY_INDEX, key_header.key);
                    }
                    else
                    {
                        file.custom_flags.insert_or_assign(IS_ENCRYPTED, false);
                    }
                }
                else
                {
                    file.custom_flags.insert_or_assign(IS_ENCRYPTED, false);
                }
            };

            lrit_demux.onProcessData =
                [this](::lrit::LRITFile &file, ccsds::CCSDSPacket &pkt, bool) -> bool
            {
                std::lock_guard<std::mutex> lock(receiving_files_mutex);
                auto it = receiving_files.find(reinterpret_cast<uintptr_t>(&file));
                if (it == receiving_files.end())
                    return true;

                ReceivingFileInfo &progress_info = it->second;
                const size_t packet_data_size = pkt.payload.size() >= 2 ? pkt.payload.size() - 2 : 0;
                progress_info.received_bytes = file.lrit_data.size() + packet_data_size;

                ::lrit::PrimaryHeader primary_header = file.getHeader<::lrit::PrimaryHeader>();
                const size_t payload_offset = primary_header.total_header_length;
                if (!progress_info.dat_header_parsed && file.lrit_data.size() >= payload_offset + 16)
                {
                    DATHeader dat_header;
                    const uint8_t *dat_data = file.lrit_data.data() + payload_offset;
                    const size_t dat_length = file.lrit_data.size() - payload_offset;
                    if (parse_dat_header(dat_data, dat_length, dat_header))
                    {
                        const uint64_t plain_bytes = (dat_header.data_bits + 7) / 8;
                        const uint64_t stored_bytes = dat_header.is_encrypted()
                                                          ? ((plain_bytes + 7) / 8) * 8
                                                          : plain_bytes;
                        progress_info.total_bytes = payload_offset + dat_header.total_header + stored_bytes;
                        progress_info.dat_header_parsed = true;
                        if (!dat_header.filename.empty())
                            progress_info.filename = dat_header.filename;
                    }
                }

                return true;
            };

            lrit_demux.onFinalizeData =
                [this](::lrit::LRITFile &file) -> void
            {
                std::lock_guard<std::mutex> lock(receiving_files_mutex);
                receiving_files.erase(reinterpret_cast<uintptr_t>(&file));
            };

            while (input_data_type == DATA_FILE ? !data_in.eof() : input_active.load())
            {
                if (input_data_type == DATA_FILE)
                    data_in.read((char *)&cadu, 1024);
                else
                    input_fifo->read((uint8_t *)&cadu, 1024);

                // Save raw CADU if requested
                if (save_raw_cadu && raw_cadu_out.is_open())
                    raw_cadu_out.write((char *)&cadu, 1024);

                std::vector<::lrit::LRITFile> files = lrit_demux.work(cadu);

                for (auto &file : files)
                    processLRITFile(file);

                if (input_data_type == DATA_FILE)
                    progress = data_in.tellg();

                if (time(NULL) % 10 == 0 && lastTime != time(NULL))
                {
                    lastTime = time(NULL);
                    logger->info("Progress " + std::to_string(round(((double)progress / (double)filesize) * 1000.0) / 10.0) + "%%");
                }
            }

            data_in.close();

            if (raw_cadu_out.is_open())
                raw_cadu_out.close();

            for (auto &segmentedDecoder : segmentedDecoders)
                if (segmentedDecoder.second.image_id != "")
                    image::save_img(segmentedDecoder.second.image, std::string(directory + "/IMAGES/" + segmentedDecoder.second.image_id).c_str());
        }

        void FY4LRITDataDecoderModule::drawUI(bool window)
        {
            ImGui::Begin("FY-4x LRIT Data Decoder", NULL, window ? 0 : NOWINDOW_FLAGS);

            // Save options status
            if (save_raw_cadu)
                ImGui::TextColored(style::theme.green, "Saving raw CADU: ON");
            else
                ImGui::TextDisabled("Saving raw CADU: OFF");
            ImGui::SameLine(200 * ui_scale);
            if (save_encrypted_dat)
                ImGui::TextColored(style::theme.green, "Saving encrypted DAT: ON");
            else
                ImGui::TextDisabled("Saving encrypted DAT: OFF");
            ImGui::SameLine(400 * ui_scale);
            if (productize_containers)
                ImGui::TextColored(style::theme.green, "Productizing containers: ON");
            else
                ImGui::TextDisabled("Productizing containers: OFF");

            std::vector<DecryptedFileInfo> saved_files_snapshot;
            {
                std::lock_guard<std::mutex> lock(saved_files_mutex);
                saved_files_snapshot = saved_files_info;
            }

            if (!saved_files_snapshot.empty())
            {
                if (ImGui::CollapsingHeader("Decrypted Products", ImGuiTreeNodeFlags_DefaultOpen))
                {
                    ImGui::BeginChild("FilesScrolling", ImVec2(0, 200 * ui_scale), true);
                    ImGui::Columns(6, "filecols", false);
                    ImGui::Text("Sat / Level"); ImGui::NextColumn();
                    ImGui::Text("Instrument"); ImGui::NextColumn();
                    ImGui::Text("Channel"); ImGui::NextColumn();
                    ImGui::Text("Timestamp (UTC)"); ImGui::NextColumn();
                    ImGui::Text("Resolution"); ImGui::NextColumn();
                    ImGui::Text("Container"); ImGui::NextColumn();
                    ImGui::Separator();

                    for (const auto &info : saved_files_snapshot)
                    {
                        std::string sat_level = info.sat_name + " " + info.level;
                        ImGui::Text("%s", sat_level.c_str()); ImGui::NextColumn();
                        ImGui::Text("%s+%s", info.instrument.c_str(), info.region.c_str()); ImGui::NextColumn();
                        ImGui::Text("%s", info.channel.c_str()); ImGui::NextColumn();
                        {
                            std::string ts = info.timestamp;
                            if (ts.size() >= 14)
                                ts = ts.substr(0, 4) + "-" + ts.substr(4, 2) + "-" + ts.substr(6, 2) + " " +
                                     ts.substr(8, 2) + ":" + ts.substr(10, 2) + ":" + ts.substr(12, 2);
                            else if (ts.size() >= 8)
                                ts = ts.substr(0, 4) + "-" + ts.substr(4, 2) + "-" + ts.substr(6, 2);
                            ImGui::Text("%s", ts.c_str());
                        }
                        ImGui::NextColumn();
                        ImGui::Text("%s", info.resolution.c_str()); ImGui::NextColumn();
                        ImGui::Text("%s", info.container_type.c_str()); ImGui::NextColumn();
                    }
                    ImGui::Columns(1);
                    ImGui::EndChild();
                }
            }
            else
            {
                ImGui::Text("Waiting for decrypted products...");
            }

            std::vector<ReceivingFileInfo> receiving_snapshot;
            {
                std::lock_guard<std::mutex> lock(receiving_files_mutex);
                for (const auto &entry : receiving_files)
                    receiving_snapshot.push_back(entry.second);
            }

            if (!receiving_snapshot.empty() && ImGui::CollapsingHeader("Receiving Files", ImGuiTreeNodeFlags_DefaultOpen))
            {
                for (const ReceivingFileInfo &info : receiving_snapshot)
                {
                    const uint64_t received = (std::min)(info.received_bytes, info.total_bytes);
                    const float fraction = info.total_bytes == 0 ? 0.0f :
                        static_cast<float>(static_cast<double>(received) / static_cast<double>(info.total_bytes));
                    const std::string overlay = std::to_string(received / 1024) + " / " +
                        std::to_string(info.total_bytes / 1024) + " KiB";

                    ImGui::TextWrapped("%s", info.filename.c_str());
                    ImGui::ProgressBar(fraction, ImVec2(ImGui::GetContentRegionAvail().x, 20 * ui_scale), overlay.c_str());
                }
            }

            if (!streamingInput)
                ImGui::ProgressBar((double)progress / (double)filesize, ImVec2(ImGui::GetContentRegionAvail().x, 20 * ui_scale));

            ImGui::End();
        }

        void FY4LRITDataDecoderModule::processDATFile()
        {
            logger->info("Processing DAT file: %s", d_input_file.c_str());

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
            if (!hdr.filename.empty())
                logger->info("DAT internal filename: %s", hdr.filename.c_str());

            std::string saved_directory = directory;
            if (saved_directory.empty())
                saved_directory = d_output_file_hint.substr(0, d_output_file_hint.rfind('/'));

            if (hdr.total_header < 16)
            {
                size_t auto_offset = 0;
                const ContainerSignature *auto_sig = detect_container(raw.data(), fsize, &auto_offset);
                if (auto_sig && auto_offset >= 16 && auto_offset < fsize)
                {
                    logger->info("Auto-detected container '%s' at offset %zu, using as payload start", auto_sig->name, auto_offset);
                    hdr.total_header = (uint32_t)auto_offset;
                }
                else
                {
                    logger->error("Invalid total_header (%u) and no container found, trying 16", hdr.total_header);
                    hdr.total_header = 16;
                }
            }
            if (hdr.total_header > fsize)
            {
                logger->error("total_header (%u) exceeds file size (%zu)", hdr.total_header, fsize);
                return;
            }
            logger->info("Payload offset=%u bytes (of %zu total)", hdr.total_header, fsize);

            size_t payload_len = fsize - hdr.total_header;
            uint8_t *payload = raw.data() + hdr.total_header;

            std::vector<uint8_t> decrypted;
            uint8_t *final_data = payload;
            size_t final_len = payload_len;

            if (hdr.is_encrypted())
            {
                auto it = decryption_keys.find(hdr.key_number);
                if (it != decryption_keys.end())
                {
                    logger->info("Decrypting with key #%d...", hdr.key_number);

                    size_t dec_len = 0;
                    uint8_t *dec = des_ecb_decrypt(payload, payload_len, it->second.data(), &dec_len);
                    if (dec)
                    {
                        trim_to_bits(dec, &dec_len, hdr.data_bits);
                        decrypted.assign(dec, dec + dec_len);
                        delete[] dec;

                        final_data = decrypted.data();
                        final_len  = decrypted.size();
                        logger->info("Decryption OK, %zu bytes", final_len);
                    }
                    else
                    {
                        logger->error("DES decryption failed, trying raw payload");
                    }
                }
                else
                {
                    logger->warn("Key #%d not found, will try raw payload", hdr.key_number);
                }
            }
            else
            {
                logger->info("No encryption, extracting container directly...");
            }

            {
                FY4ImageProductInfo product_info;
                FY4ProductDataType product_data_type = FY4ProductDataType::UNKNOWN;
                if (!hdr.filename.empty() &&
                    parse_fy4_image_product_info(hdr.filename, product_info))
                    product_data_type = detect_fy4_product_data_type(product_info, hdr.container_trailer);

                if (product_data_type == FY4ProductDataType::RGB888)
                {
                    image::Image img = decodeFY4CRGB888(final_data, final_len);
                    if (img.raw_data() == nullptr)
                    {
                        logger->warn("FY4C EVTE RGB888 payload has %zu bytes; expected 4050000. Falling back to raw output.",
                                     final_len);
                    }
                    else
                    {
                        std::string img_dir = saved_directory + "/IMAGES";
                        if (!std::filesystem::exists(img_dir))
                            std::filesystem::create_directory(img_dir);

                        const std::string image_id = make_output_stem(hdr.filename);
                        const std::string out_path = img_dir + "/" + image_id + ".png";
                        image::save_img(img, out_path);
                        logger->info("FY4C EVTE RGB888 image saved: %s", out_path.c_str());
                        recordReceivedFile(hdr.filename, "RGB888");
                        return;
                    }
                }

                size_t sig_offset = 0;
                const ContainerSignature *sig = detect_container(final_data, final_len, &sig_offset);
                if (sig)
                {
                    if ((product_data_type == FY4ProductDataType::NETCDF3 &&
                         std::string(sig->name) != "NetCDF3") ||
                        (product_data_type == FY4ProductDataType::JPEG &&
                         std::string(sig->name) != "JPEG") ||
                        (product_data_type == FY4ProductDataType::PNG &&
                         std::string(sig->name) != "PNG"))
                        logger->warn("DAT trailer product type does not match detected %s container", sig->name);

                    uint8_t *extracted = final_data + sig_offset;
                    size_t extracted_len = final_len - sig_offset;

                    if (!productize_containers && sig->is_image)
                    {
                        std::string raw_dir = saved_directory + "/IMAGES";
                        if (!std::filesystem::exists(raw_dir))
                            std::filesystem::create_directory(raw_dir);

                        std::string raw_path = raw_dir + "/" + make_output_stem(hdr.filename) + sig->extension;
                        std::ofstream raw_file(raw_path, std::ios::binary);
                        raw_file.write((char *)extracted, extracted_len);
                        raw_file.close();
                        logger->info("%s saved raw: %s (%zu bytes)", sig->name, raw_path.c_str(), extracted_len);
                        if (!hdr.filename.empty())
                            recordReceivedFile(hdr.filename, sig->name);
                        return;
                    }

                    if (sig->is_image)
                    {
                        const bool has_product_info = !hdr.filename.empty() &&
                                                      parse_fy4_image_product_info(hdr.filename, product_info);
                        const bool is_l1_fdi = has_product_info && product_info.is_l1_fdi_channel();
                        const bool is_l2_mult = has_product_info && product_info.is_l2_swci_mult();
                        image::Image img;
                        if (sig->name == std::string("PNG"))
                            img = decodePNG(extracted, extracted_len);
                        else if (is_l1_fdi)
                            img = decodeL1FDIJPEG(extracted, extracted_len);
                        else if (is_l2_mult)
                            img = decodeL2MULTJPEG(extracted, extracted_len);
                        else
                            img = decodeL1FDIJPEG(extracted, extracted_len);

                        std::string image_id;
                        std::string sat_name;
                        int channel = -1;
                        std::string timestamp;
                        std::tm scanTimestamp = {};

                        if (!hdr.filename.empty() && parse_fy4_filename(hdr.filename, sat_name, channel, timestamp))
                        {
                            try
                            {
                                scanTimestamp.tm_year = std::stoi(timestamp.substr(0, 4)) - 1900;
                                scanTimestamp.tm_mon  = std::stoi(timestamp.substr(4, 2)) - 1;
                                scanTimestamp.tm_mday = std::stoi(timestamp.substr(6, 2));
                                scanTimestamp.tm_hour = std::stoi(timestamp.substr(8, 2));
                                scanTimestamp.tm_min  = std::stoi(timestamp.substr(10, 2));
                                scanTimestamp.tm_sec  = 0;
                            }
                            catch (...) {}
                        }

                        if (scanTimestamp.tm_year > 0)
                            image_id = getHRITImageFilename(&scanTimestamp, sat_name.empty() ? "FY4" : sat_name, channel >= 0 ? channel : 0);
                        if (image_id.empty())
                            image_id = make_output_stem(d_input_file);

                        std::string img_dir = saved_directory + "/IMAGES";
                        if (!std::filesystem::exists(img_dir))
                            std::filesystem::create_directory(img_dir);

                        if (is_l1_fdi && saveL1FDIProduct(hdr.filename, img))
                        {
                            logger->info("L1 FDI image added to product: %s", hdr.filename.c_str());
                        }
                        else if (is_l2_mult && saveL2MULTProduct(hdr.filename, img))
                        {
                            logger->info("L2 SWCI MULT image added to product: %s", hdr.filename.c_str());
                        }
                        else if (sig->name == std::string("JPEG"))
                        {
                            std::string out_path = img_dir + "/" + image_id;
                            image::save_img(img, out_path);
                            logger->info("Image saved: %s", out_path.c_str());
                        }
                        else
                        {
                            std::string out_path = img_dir + "/" + image_id + sig->extension;
                            std::ofstream outfile(out_path, std::ios::binary);
                            outfile.write((char *)extracted, extracted_len);
                            outfile.close();
                            logger->info("%s saved: %s (%zu bytes)", sig->name, out_path.c_str(), extracted_len);
                        }

                        if (img.raw_data() != nullptr && img.width() > 0 && img.height() > 0)
                        {
                            int disp_channel = channel >= 0 ? channel : 0;
                            if (all_wip_images.count(disp_channel) == 0)
                                all_wip_images.insert({disp_channel, std::make_unique<wip_images>()});
                            auto &wip = all_wip_images[disp_channel];
                            wip->imageStatus = SAVING;
                            wip->img_width = (std::min)(static_cast<int>(img.width()), 1000);
                            wip->img_height = (std::min)(static_cast<int>(img.height()), 1000);
                            wip->textureBuffer = new uint32_t[1000 * 1000];
                            image::Image display_img = img;
                            display_img.resize(1000, 1000);
                            image::image_to_rgba(display_img, wip->textureBuffer);
                            wip->hasToUpdate = true;
                        }

                        if (!hdr.filename.empty())
                            recordReceivedFile(hdr.filename, sig->name);
                    }
                    else
                    {
                        std::string lrit_dir = saved_directory + "/LRIT";
                        if (!std::filesystem::exists(lrit_dir))
                            std::filesystem::create_directory(lrit_dir);

                        std::string out_name;
                        if (!hdr.filename.empty())
                            out_name = hdr.filename;
                        else
                            out_name = make_output_stem(d_input_file);

                        size_t dot = out_name.rfind('.');
                        if (dot != std::string::npos)
                            out_name = out_name.substr(0, dot);
                        out_name += sig->extension;

                        std::string out_path = lrit_dir + "/" + out_name;
                        std::ofstream outfile(out_path, std::ios::binary);
                        outfile.write((char *)extracted, extracted_len);
                        outfile.close();

                        logger->info("Data saved: %s (%s)", out_path.c_str(), sig->name);
                        const uint64_t declared_payload_bytes = (hdr.data_bits + 7) / 8;
                        if (declared_payload_bytes != 0)
                        {
                            if (extracted_len == declared_payload_bytes)
                                logger->info("DAT payload size verified: %zu bytes", extracted_len);
                            else
                                logger->warn("DAT payload size mismatch: declared %llu bytes, wrote %zu bytes (difference %lld)",
                                             (unsigned long long)declared_payload_bytes, extracted_len,
                                             (long long)extracted_len - (long long)declared_payload_bytes);
                        }

                        if (!hdr.filename.empty())
                            recordReceivedFile(hdr.filename, sig->name);
                    }
                }
                else
                {
                    logger->warn("No known container signature found");
                    std::string dbg_path = saved_directory + "/" + make_output_stem(d_input_file) + ".decrypted.bin";
                    std::ofstream dbg_out(dbg_path, std::ios::binary);
                    dbg_out.write((char *)final_data, final_len);
                    dbg_out.close();
                    logger->info("Raw data dump saved to: %s", dbg_path.c_str());
                    const uint64_t declared_payload_bytes = (hdr.data_bits + 7) / 8;
                    if (declared_payload_bytes != 0)
                    {
                        if (final_len == declared_payload_bytes)
                            logger->info("DAT payload size verified: %zu bytes", final_len);
                        else
                            logger->warn("DAT payload size mismatch: declared %llu bytes, wrote %zu bytes (difference %lld)",
                                         (unsigned long long)declared_payload_bytes, final_len,
                                         (long long)final_len - (long long)declared_payload_bytes);
                    }
                }
            }
        }

        std::string FY4LRITDataDecoderModule::getID()
        {
            return "fy4_lrit_data_decoder";
        }

        std::vector<std::string> FY4LRITDataDecoderModule::getParameters()
        {
            return {"save_encrypted_dat", "save_raw_cadu", "productize_containers"};
        }

        std::shared_ptr<ProcessingModule> FY4LRITDataDecoderModule::getInstance(std::string input_file, std::string output_file_hint, nlohmann::json parameters)
        {
            return std::make_shared<FY4LRITDataDecoderModule>(input_file, output_file_hint, parameters);
        }
    } // namespace lrit
} // namespace fy4
