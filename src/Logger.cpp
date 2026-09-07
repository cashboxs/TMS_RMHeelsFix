#include "PCH.h"
#include "Logger.h"

namespace TMS::RMHeelFix
{
    bool InitializeLogger(bool debugLog)
    {
        auto logDir = SKSE::log::log_directory();
        if (!logDir) {
            return false;
        }

        auto path = *logDir;
        path /= "TMS_RMHeelFix.log";

        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string(), true);
        auto logger = std::make_shared<spdlog::logger>("TMS_RMHeelFix", std::move(sink));
        spdlog::set_default_logger(std::move(logger));
        spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
        spdlog::set_level(debugLog ? spdlog::level::debug : spdlog::level::info);
         
        spdlog::flush_on(debugLog ? spdlog::level::debug : spdlog::level::info);
        return true;
    }
}
