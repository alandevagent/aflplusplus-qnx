// Fuzz the CAN database (.dbc) parser from GENIVI/COVESA CANdb (as ported by qnx-ports).
//
// DBC files describe every message and signal on a vehicle's CAN buses; tools that decode bus
// traffic load them, often from suppliers. The harness hands the input to DBCParser::parse(),
// which is declared noexcept: an exception escaping it ends the process, as a crash would.
#include "dbcparser.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <spdlog/sinks/null_sink.h>
#include <spdlog/spdlog.h>

std::shared_ptr<spdlog::logger> kDefaultLogger =
    std::make_shared<spdlog::logger>("fuzz", std::make_shared<spdlog::sinks::null_sink_mt>());

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    CANdb::DBCParser parser;
    const auto result = parser.parse(std::string(reinterpret_cast<const char*>(data), size));
    (void)result;
    return 0;
}
