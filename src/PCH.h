#pragma once

// CommonLib first: the vendored SkyrimNet API header includes <windows.h>.
#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace std::literals;
using json = nlohmann::json;
namespace logger = SKSE::log;
