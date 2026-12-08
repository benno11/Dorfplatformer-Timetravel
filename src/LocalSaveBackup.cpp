#include "LocalSaveBackup.h"
#include "SaveFormat.h"
#include "monocypher.h"
#include <cstring>
#include <fstream>
#include <optional>

namespace LocalSaveBackup {
namespace {
constexpr char backupMagic[] = "DFBAK001";
constexpr size_t saltOffset = 8, nonceOffset = 24, tagOffset = 48, dataOffset = 64;
constexpr size_t maxBytes = 8 * 1024 * 1024, maxSlotBytes = 1024 * 1024;
constexpr uint32_t memoryBlocks = 65536;
struct WipedBytes : Bytes {
    using Bytes::Bytes;
    ~WipedBytes() { if (!empty()) crypto_wipe(data(), size()); }
};
struct BackupKey {
    SecretData::Key bytes{};
    ~BackupKey() { crypto_wipe(bytes.data(), bytes.size()); }
};
bool derive(BackupKey& key, const std::string& password, const unsigned char* salt) {
    if (password.size() < 12 || password.size() > 256) return false;
    WipedBytes memory(static_cast<size_t>(memoryBlocks) * 1024);
    crypto_argon2(key.bytes.data(), static_cast<uint32_t>(key.bytes.size()), memory.data(),
        {CRYPTO_ARGON2_ID, memoryBlocks, 3, 1},
        {reinterpret_cast<const unsigned char*>(password.data()), salt,
         static_cast<uint32_t>(password.size()), 16}, crypto_argon2_no_extras);
    return true;
}
bool readFile(const std::filesystem::path& path, Bytes& data, size_t limit) {
    const auto status = std::filesystem::symlink_status(path);
    if (!std::filesystem::is_regular_file(status)) return false;
    const auto size = std::filesystem::file_size(path);
    if (size > limit) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    data.resize(static_cast<size_t>(size));
    if (!data.empty()) in.read(reinterpret_cast<char*>(data.data()), data.size());
    return in.good() && in.peek() == std::char_traits<char>::eof();
}
bool validSlot(const Bytes& bytes) {
    return !bytes.empty() && bytes.size() <= maxSlotBytes &&
        SaveFormat::decode(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size())).has_value();
}
bool readSlot(const std::filesystem::path& path, std::optional<Bytes>& slot) {
    if (std::filesystem::symlink_status(path).type() == std::filesystem::file_type::not_found) {
        slot.reset(); return true;
    }
    Bytes bytes;
    if (!readFile(path, bytes, maxSlotBytes)) return false;
    slot = std::move(bytes);
    return true;
}
bool putSlot(const std::filesystem::path& path, const std::optional<Bytes>& slot) {
    try {
        if (slot) {
            std::filesystem::create_directories(path.parent_path());
            return SecretData::writeAtomic(path, *slot);
        }
        std::error_code ec;
        std::filesystem::remove(path, ec);
        return !ec;
    } catch (...) { return false; }
}
}

bool seal(const Json& value, const std::string& password, Bytes& encrypted) {
    try {
        WipedBytes plain;
        static_cast<Bytes&>(plain) = Json::to_cbor(value);
        if (plain.empty() || plain.size() > maxBytes - dataOffset) return false;
        Bytes result(dataOffset + plain.size());
        std::memcpy(result.data(), backupMagic, 8);
        if (!SecretData::randomBytes(result.data() + saltOffset, 16) ||
            !SecretData::randomBytes(result.data() + nonceOffset, 24)) return false;
        BackupKey key;
        if (!derive(key, password, result.data() + saltOffset)) return false;
        crypto_aead_lock(result.data() + dataOffset, result.data() + tagOffset, key.bytes.data(),
            result.data() + nonceOffset, result.data(), tagOffset, plain.data(), plain.size());
        encrypted = std::move(result);
        return true;
    } catch (...) { return false; }
}
bool open(const Bytes& encrypted, const std::string& password, Json& value) {
    try {
        if (encrypted.size() <= dataOffset || encrypted.size() > maxBytes ||
            std::memcmp(encrypted.data(), backupMagic, 8) != 0) return false;
        BackupKey key;
        if (!derive(key, password, encrypted.data() + saltOffset)) return false;
        WipedBytes plain(encrypted.size() - dataOffset);
        if (crypto_aead_unlock(plain.data(), encrypted.data() + tagOffset, key.bytes.data(),
                encrypted.data() + nonceOffset, encrypted.data(), tagOffset,
                encrypted.data() + dataOffset, plain.size()) != 0) return false;
        auto decoded = Json::from_cbor(plain);
        if (!decoded.is_object()) return false;
        value = std::move(decoded);
        return true;
    } catch (...) { return false; }
}
bool capture(const Slots& slots, const Json& protectedSave, const std::string& edition, Json& value) {
    try {
        if (protectedSave.value("version", 0) != 1 || !protectedSave.at("achievements").is_object()) return false;
        Json saved = Json::array();
        for (const auto& path : slots) {
            std::optional<Bytes> bytes;
            if (!readSlot(path, bytes) || (bytes && !validSlot(*bytes))) return false;
            if (bytes) {
                // Preserve both compact and older binary save formats exactly.
                // Legacy JSON files are scrubbed of private account fields.
                const std::string_view raw(reinterpret_cast<const char*>(bytes->data()), bytes->size());
                if (bytes->size() != SaveFormat::headerSize && raw.substr(0, SaveFormat::magic.size()) != SaveFormat::magic) {
                    auto doc = SaveFormat::decode(raw);
                    SecretData::scrubLegacy(*doc);
                    const auto cleaned = doc->dump();
                    bytes = Bytes(cleaned.begin(), cleaned.end());
                }
                saved.push_back(Json::binary(std::move(*bytes)));
            } else saved.push_back(nullptr);
        }
        // Account credentials are deliberately not portable. The protected
        // achievement data is authenticated by Store before capture.
        Json result = {{"schema", 1}, {"edition", edition}, {"slots", std::move(saved)},
                       {"protected", {{"version", 1}, {"achievements", protectedSave.at("achievements")}}}};
        if (!valid(result, edition)) return false;
        value = std::move(result);
        return true;
    } catch (...) { return false; }
}
bool valid(const Json& value, const std::string& edition) {
    try {
        if (value.at("schema") != 1 || value.at("edition") != edition) return false;
        const auto& slots = value.at("slots");
        if (!slots.is_array() || slots.size() != 3) return false;
        for (const auto& slot : slots)
            if (!slot.is_null() && (!slot.is_binary() || !validSlot(slot.get_binary()))) return false;
        const auto& secret = value.at("protected");
        if (!secret.is_object() || secret.at("version") != 1 || !secret.at("achievements").is_object()) return false;
        const auto& achievements = secret.at("achievements");
        for (const auto* key : {"unlocked", "campaign_coins", "button_areas"}) {
            if (!achievements.contains(key)) continue;
            const auto& list = achievements.at(key);
            if (!list.is_array() || list.size() > 100000) return false;
            for (const auto& entry : list) {
                if (std::strcmp(key, "button_areas") == 0) {
                    if (!entry.is_number_integer() || entry < 11 || entry > 63) return false;
                } else if (!entry.is_string() || entry.get_ref<const std::string&>().size() > 4096) return false;
            }
        }
        return true;
    } catch (...) { return false; }
}
bool write(const std::filesystem::path& path, const Json& value, const std::string& password) {
    try {
        Bytes encrypted;
        if (!seal(value, password, encrypted)) return false;
        std::filesystem::create_directories(path.parent_path());
        return SecretData::writeAtomic(path, encrypted);
    } catch (...) { return false; }
}
bool read(const std::filesystem::path& path, const std::string& password, Json& value) {
    try {
        Bytes bytes;
        return readFile(path, bytes, maxBytes) && open(bytes, password, value);
    } catch (...) { return false; }
}
bool restore(const Slots& slots, SecretData::Store& store, const Json& currentProtected,
             const Json& value, const std::string& edition, std::string& error) {
    if (!valid(value, edition)) { error = "Invalid backup or wrong game edition."; return false; }
    std::array<std::optional<Bytes>, 3> previous, next;
    Json secret;
    try {
        if (currentProtected.value("version", 0) != 1 || !currentProtected.at("account").is_object()) {
            error = "Current protected save is unavailable."; return false;
        }
        secret = currentProtected;
        secret["achievements"] = value.at("protected").at("achievements");
        for (size_t i = 0; i < slots.size(); ++i) {
            if (!readSlot(slots[i], previous[i])) { error = "Could not read current slots."; return false; }
            const auto& item = value.at("slots").at(i);
            if (!item.is_null()) {
                const auto& bytes = item.get_binary();
                const std::string_view raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
                if (bytes.size() != SaveFormat::headerSize && raw.substr(0, SaveFormat::magic.size()) != SaveFormat::magic) {
                    auto doc = SaveFormat::decode(raw);
                    SecretData::scrubLegacy(*doc);
                    const auto cleaned = doc->dump();
                    next[i] = Bytes(cleaned.begin(), cleaned.end());
                } else next[i] = Bytes(bytes.begin(), bytes.end());
            }
        }
    } catch (...) { error = "Could not prepare restore."; return false; }
    size_t written = 0;
    for (; written < slots.size(); ++written) if (!putSlot(slots[written], next[written])) break;
    if (written == slots.size() && store.save(secret)) { error.clear(); return true; }
    bool rolledBack = true;
    for (size_t i = 0; i < written; ++i)
        if (!putSlot(slots[i], previous[i])) rolledBack = false;
    error = rolledBack ? "Restore failed. Previous saves retained." :
        "Restore failed and rollback was incomplete. Keep the encrypted backup and retry.";
    return false;
}
}
