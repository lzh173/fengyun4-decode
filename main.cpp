#include "core/plugin.h"
#include "core/config.h"
#include "logger.h"
#include "core/module.h"

#include "fy4/module_fy4_lrit_data_decoder.h"

class FengYun4Support : public satdump::Plugin
{
public:
    std::string getID()
    {
        return "fenyun4_support";
    }

    void init()
    {
        auto &instruments = satdump::config::main_cfg["viewer"]["instruments"];
        if (!instruments.contains("fy4_agri"))
        {
            instruments["fy4_agri"] = {
                {"handler", "image_handler"},
                {"name", "FY-4 AGRI"},
                {"rgb_composites", {
                    {"C002 Pseudo-color", {
                        {"equation", "chC002"},
                        {"equalize", true},
                        {"apply_lut", true},
                        {"autogen", true}
                    }}
                }}
            };
        }

        satdump::eventBus->register_handler<RegisterModulesEvent>(registerPluginsHandler);
    }

    static void registerPluginsHandler(const RegisterModulesEvent &evt)
    {
        REGISTER_MODULE_EXTERNAL(evt.modules_registry, fy4::lrit::FY4LRITDataDecoderModule);
    }
};

PLUGIN_LOADER(FengYun4Support)
