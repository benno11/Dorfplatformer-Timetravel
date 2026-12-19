#pragma once

#include <string>
#include <SDL3/SDL.h>
#include "LevelVerification.h"

struct LevelEntry {
    std::string label;
    std::string path;
    int difficulty = 0;
    int downloads = 0;
    int likes = 0;
    int dislikes = 0;
};

std::string OpenLocalLevelEditorForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& initialPath, bool* playRequested = nullptr,
                                       bool androidPauseButtonEnabled = true);
std::string PromptAuthenticatorCode(SDL_Window* win, SDL_Renderer* ren);
std::string PromptSaveBackupPassword(SDL_Window* win, SDL_Renderer* ren, const std::string& title);
std::string PromptLocalServerAddressForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& initialAddress, SDL_Texture* background = nullptr);
std::string PromptLevelSearchForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& initialQuery, SDL_Texture* background = nullptr);
std::string RenameLocalLevelForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& path, std::string& status);
bool ResizeLocalLevelForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& path, std::string& status, SDL_Texture* background = nullptr);
bool uploadLocalLevelToServer(const LevelEntry& level, std::string& statusText);
