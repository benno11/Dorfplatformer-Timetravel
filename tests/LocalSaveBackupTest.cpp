#include "LocalSaveBackup.h"
#include "SaveFormat.h"
#include <cstdlib>
#include <iostream>

using namespace LocalSaveBackup;
void check(bool ok, const char* message) {
    if (!ok) { std::cerr << message << '\n'; std::exit(1); }
}
int main() {
    const auto root = std::filesystem::temp_directory_path() / "df-local-backup-test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    Slots slots{root / "one", root / "two", root / "three"};
    const Json protectedSave = {{"version",1}, {"achievements",{{"unlocked",Json::array({"complete_level"})}}},
        {"account",{{"server_url","https://example.test"},{"username","creator"},{"auth_token","not-for-backup"}}}};
    const auto encoded = SaveFormat::encode({{"resume_world",2},{"resume_level",1}});
    check(SecretData::writeAtomic(slots[0], Bytes(encoded.begin(), encoded.end())), "write slot");
    Json captured;
    check(capture(slots, protectedSave, "full", captured), "capture");
    check(!captured["protected"].contains("account"), "no credentials in backup");
    check(captured["slots"][1].is_null(), "missing slots");
    Bytes encrypted, another;
    const std::string password = "a strong backup password";
    check(seal(captured,password,encrypted), "seal");
    check(seal(captured,password,another) && encrypted != another, "random salt/nonce");
    Json decoded;
    check(!open(encrypted,"wrong password!",decoded), "wrong password accepted");
    auto damaged = encrypted; damaged.back() ^= 1;
    check(!open(damaged,password,decoded), "tampering accepted");
    check(open(encrypted,password,decoded) && decoded == captured, "round trip");
    check(!valid(decoded,"lite"), "edition mismatch");
    auto provider = [](bool, SecretData::Key& key) { key.fill(7); return true; };
    SecretData::Store secret(root,"full",provider);
    check(secret.save(protectedSave), "save current protected");
    check(SecretData::writeAtomic(slots[1], Bytes(encoded.begin(),encoded.end())), "write extra slot");
    std::string error;
    check(restore(slots,secret,protectedSave,decoded,"full",error), "restore");
    check(!std::filesystem::exists(slots[1]), "empty slot not restored");
    Json actual;
    check(secret.load(actual) == SecretData::Store::Result::Loaded, "load protected");
    check(actual == protectedSave, "protected achievements or current session lost");
    check(write(root/"backup.dfbackup",captured,password), "write file");
    check(read(root/"backup.dfbackup",password,decoded), "read file");
    std::filesystem::remove_all(root);
    std::cout << "Local backup tests passed\n";
}
