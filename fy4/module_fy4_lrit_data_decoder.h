#pragma once

#include "core/module.h"
#include "data/lrit_data.h"
#include "common/lrit/lrit_file.h"
#include "common/lrit/lrit_productizer.h"
#include "dat_decryptor.h"
#include <vector>
#include <mutex>

namespace fy4
{
    namespace lrit
    {
        class FY4LRITDataDecoderModule : public ProcessingModule
        {
        protected:
            std::atomic<uint64_t> filesize;
            std::atomic<uint64_t> progress;

            std::string directory;

            // Module parameters
            bool save_encrypted_dat = false;
            bool save_raw_cadu = false;
            bool productize_containers = true;

            // Output file streams for raw saving
            std::ofstream raw_cadu_out;

            enum CustomFileParams
            {
                IS_ENCRYPTED,
                KEY_INDEX,
                JPG_COMPRESSED,
            };

            struct wip_images
            {
                lrit_image_status imageStatus = RECEIVING;
                int img_width = 0, img_height = 0;

                // UI Stuff
                bool hasToUpdate = false;
                unsigned int textureID = 0;
                uint32_t *textureBuffer = nullptr;
            };

            std::map<int, SegmentedLRITImageDecoder> segmentedDecoders;
            std::map<int, std::unique_ptr<wip_images>> all_wip_images;

            // Decryption key map: key_index -> 8-byte DES key
            std::map<int, std::array<uint8_t, 8>> decryption_keys;
            ::lrit::LRITProductizer productizer;

            // Info about decrypted files for UI display
            struct DecryptedFileInfo
            {
                std::string sat_name;        // FY4B
                std::string instrument;      // AGRI
                std::string region;          // REGC
                std::string level;           // L1 / L2
                std::string channel;         // C002
                std::string timestamp;       // 20260723074500
                std::string resolution;      // 1000M
                std::string container_type;  // JPEG / HDF5 / etc
                std::string filename;        // original filename
            };
            std::vector<DecryptedFileInfo> saved_files_info;
            std::mutex saved_files_mutex;

            struct ReceivingFileInfo
            {
                std::string filename;
                uint64_t received_bytes = 0;
                uint64_t total_bytes = 0;
                bool dat_header_parsed = false;
            };

            std::mutex receiving_files_mutex;
            std::map<uintptr_t, ReceivingFileInfo> receiving_files;

            void processLRITFile(::lrit::LRITFile &file);
            void processDATFile();
            void loadDecryptionKeys();
            bool saveL1FDIProduct(const std::string &filename, image::Image img);
            bool saveL2MULTProduct(const std::string &filename, image::Image img);
            void recordReceivedFile(const std::string &filename, const std::string &container_type);
            static image::Image decodeL1FDIJPEG(const uint8_t *data, size_t length);
            static image::Image decodeL2MULTJPEG(const uint8_t *data, size_t length);
            static image::Image decodePNG(const uint8_t *data, size_t length);
            static image::Image decodeFY4CRGB888(const uint8_t *data, size_t length);

            // Helper from module_fy4_lrit_data_decoder_proc.cpp
            static std::string getHRITImageFilename(std::tm *timeReadable, std::string sat_name, int channel);

        public:
            FY4LRITDataDecoderModule(std::string input_file, std::string output_file_hint, nlohmann::json parameters);
            ~FY4LRITDataDecoderModule();
            void process();
            void drawUI(bool window);
            std::vector<ModuleDataType> getInputTypes();
            std::vector<ModuleDataType> getOutputTypes();

        public:
            static std::string getID();
            virtual std::string getIDM() { return getID(); };
            static std::vector<std::string> getParameters();
            static std::shared_ptr<ProcessingModule> getInstance(std::string input_file, std::string output_file_hint, nlohmann::json parameters);
        };
    } // namespace lrit
} // namespace fy4
