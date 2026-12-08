#pragma once
#include "SecretSave.h"
#include <array>
#include <filesystem>
#include <string>
#include <vector>

namespace LocalSaveBackup {
using Json = nlohmann::json;
using Slots = std::array<std::filesystem::path, 3>;
using Bytes = std::vector<unsigned char>;

// A portable password envelope, with a fixed versioned KDF policy.
bool seal(const Json& value, const std::string& password, Bytes& encrypted);
bool open(const Bytes& encrypted, const std::string& password, Json& value);
bool capture(const Slots& slots, const Json& protectedSave, const std::string& edition, Json& value);
bool valid(const Json& value, const std::string& edition);
bool write(const std::filesystem::path& path, const Json& value, const std::string& password);
bool read(const std::filesystem::path& path, const std::string& password, Json& value);

// All slots are validated before modification; protected state is written last.
// The current account session stays on the device and is not imported.
bool restore(const Slots& slots, SecretData::Store& store, const Json& currentProtected,
             const Json& value, const std::string& edition, std::string& error);
}
