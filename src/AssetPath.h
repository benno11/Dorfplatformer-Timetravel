#pragma once

#include <string>
#include <future>
#include "LocalServerSettings.h"

LocalServer::Preferences GetLocalServerPreferences();
bool SaveLocalServerPreferences(const LocalServer::Preferences& prefs);
std::string IntegratedLevelServerStatus();
bool UploadIntegratedLevel(const std::string& payload,std::string& status);

std::string ResolveAssetPath(const std::string& path);
std::string ReadTextFile(const std::string& path);
// Unauthenticated public configuration transport (updates and feature experiments); available in Lite.
std::string ReadUpdateManifest(const std::string& url);
// Poll the returned future from a game/menu update; do not block on get().
std::future<std::string> ReadTextFileAsync(std::string path);
bool FileExists(const std::string& path);
std::string GetAppSaveRootPath();
void SetLevelServerUrl(const std::string& url);
std::string GetLevelServerUrl();
void SetLevelServerAuthToken(const std::string& token);
std::string GetLevelServerAuthToken();
void SetLevelServerAccountUsername(const std::string& username);
std::string GetLevelServerAccountUsername();

// Best-effort remote revocation before clearing local credentials.
void RevokeLevelServerSession();
