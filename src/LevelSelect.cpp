#include "UnifiedMenuStyle.h"
#include <memory>
#include "EditorCanvas.h"
#include "UiScale.h"
#include "ResizeHoldRepeat.h"
#include "ModalBackdrop.h"
#include "PauseUiIcons.h"
#include "DefaultTiles.h"
#include "GeneratedTerrain.h"
#include "TileRendering.h"
#include "IosAppSleep.h"
#include "MenuFocus.h"
#include "MenuScriptTemplate.h"
#include "BuildInfo.h"
#include "LevelSelect.h"
#include "monocypher.h"
#include "AssetPath.h"
#include "NetworkTransport.h"
#include "TouchPauseButton.h"
#include "TouchControlStyle.h"

#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <nlohmann/json.hpp>
#if defined(__ANDROID__)
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif

#include "TextRenderer.h"
#include "GameSupport.h"
#include "LevelLoader.h"
#include "LevelParameterObjects.h"
#include "EditorObjectTools.h"
#include "EditorBrush.h"
#include "ButtonAnimation.h"
#include "LocalLevelEdits.h"
#include "ObjectIds.h"
#include "InputSystem.h"
#include "Platform.h"
#if defined(HAVE_CURL) && HAVE_CURL
#include <curl/curl.h>
#endif

namespace {
std::unordered_map<int, std::string> defaultEditorObjectTypes() {
    return {
        {31, "spring"},
        {46, "bumper"},
        {57, "fast_travel_up"},
        {58, "fast_travel_down"},
        {59, "fast_travel_left"},
        {60, "fast_travel_right"},
        {61, "fast_travel_exit"},
        {62, "level_wrap_x"},
        {63, "level_wrap_y"},
        {69, "disable_wrap_x"},
        {70, "disable_wrap_y"},
        {64, "key"},
        {65, "door"},
        {67, "end_sign"},
        {ObjectIds::Pickup, "pickup"},
        {ObjectIds::Goal, "goal"},
        {ObjectIds::ShellChraker, "shell_chraker"},
        {ObjectIds::MovingPlatform, "moving_platform"},
        {ObjectIds::Shield, "shield"},
        {ObjectIds::CameraExclusion, "camera_exclusion"},
        {ObjectIds::DiagonalCameraExclusion, "diagonal_camera_exclusion"},
        {ObjectIds::BossCameraOverride, "boss_camera_override"},
    };
}

std::string editorObjectLabelFromType(const std::string& type, int id) {
    std::string label = type.empty() ? "object" : type;
    for (char& ch : label) {
        if (ch == '_' || ch == '-') ch = ' ';
        else ch = (char)std::toupper((unsigned char)ch);
    }
    return label + " (" + std::to_string(id) + ")";
}

std::vector<int> loadEditorObjectPalette(std::unordered_map<int, std::string>& objectTypeById) {
    objectTypeById = defaultEditorObjectTypes();
    for (const auto& d : LevelParameters::definitions) objectTypeById[d.id] = d.label;
    std::vector<int> palette{31, 46, 57, 58, 59, 60, 61, 67};

    const std::string text = ReadTextFile("object_type_map.json");
    if (!text.empty()) {
        try {
            const nlohmann::json mapJson = nlohmann::json::parse(text);
            if (mapJson.is_object()) {
                std::vector<int> mappedIds;
                for (auto it = mapJson.begin(); it != mapJson.end(); ++it) {
                    int id = 0;
                    try {
                        id = std::stoi(it.key());
                    } catch (...) {
                        continue;
                    }
                    if (id <= 0 || !it.value().is_string()) continue;
                    if (objectTypeById.find(id) == objectTypeById.end()) {
                        objectTypeById[id] = it.value().get<std::string>();
                    }
                    if (std::find(palette.begin(), palette.end(), id) == palette.end()) {
                        mappedIds.push_back(id);
                    }
                }
                std::sort(mappedIds.begin(), mappedIds.end());
                for (int id : mappedIds) {
                    if (std::find(palette.begin(), palette.end(), id) == palette.end()) {
                        palette.push_back(id);
                    }
                }
            }
        } catch (...) {}
    }

    for (const auto& [id, type] : objectTypeById) {
        (void)type;
        if (std::find(palette.begin(), palette.end(), id) == palette.end()) {
            palette.push_back(id);
        }
    }
    // Keep the established first choices, then put all additional IDs in a stable order.
    std::sort(palette.begin() + 8, palette.end());
    return palette;
}

#if defined(__ANDROID__)
void ShowAndroidSoftKeyboard(int x, int y, int w, int h) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return;
    jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
    if (!cls) return;
    jmethodID mid = env->GetStaticMethodID(cls, "showSoftKeyboard", "(IIII)Z");
    if (mid) {
        (void)env->CallStaticBooleanMethod(cls, mid, (jint)x, (jint)y, (jint)w, (jint)h);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    }
    env->DeleteLocalRef(cls);
}

void HideAndroidSoftKeyboard() {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    if (!env) return;
    jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
    if (!cls) return;
    jmethodID mid = env->GetStaticMethodID(cls, "hideSoftKeyboard", "()V");
    if (mid) {
        env->CallStaticVoidMethod(cls, mid);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    }
    env->DeleteLocalRef(cls);
}
#endif

bool isHttpUrl(const std::string& path) {
    std::string p = path;
    std::transform(p.begin(), p.end(), p.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    return p.rfind("http://", 0) == 0 || p.rfind("https://", 0) == 0;
}

std::string sanitizeFilePart(const std::string& in) {
    std::string out;
    out.reserve(in.size());
    for (char ch : in) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            out.push_back(ch);
        } else {
            out.push_back('_');
        }
    }
    if (out.empty()) out = "level";
    return out;
}

int parseTileIdFromFrameName(const std::string& name, bool requireFullNumeric) {
    if (name.empty()) return -1;
    size_t digitsEnd = 0;
    while (digitsEnd < name.size() && std::isdigit((unsigned char)name[digitsEnd])) ++digitsEnd;
    if (digitsEnd == 0) return -1;
    if (requireFullNumeric && digitsEnd != name.size()) return -1;
    int id = -1;
    try { id = std::stoi(name.substr(0, digitsEnd)); } catch (...) { return -1; }
    return id >= 0 ? id : -1;
}

void drawChromeButton(SDL_Renderer* ren, const SDL_Rect& rect, bool active) {
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, active ? 68 : 44, active ? 92 : 56, active ? 138 : 74, 255);
    SDL_RenderFillRect(ren, &rect);
    SDL_SetRenderDrawColor(ren, 160, 182, 212, 255);
    SDL_RenderDrawRect(ren, &rect);
    if (active) {
        SDL_Rect inner{rect.x + 2, rect.y + 2, std::max(0, rect.w - 4), std::max(0, rect.h - 4)};
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 32);
        SDL_RenderDrawRect(ren, &inner);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

std::string localLevelsFolderPath();
std::string RunLocalLevelRenamePrompt(SDL_Window* win, SDL_Renderer* ren, const std::string& initialName,
    const std::string& title = "", const std::string& fieldLabel = "", bool password = false, SDL_Texture* background = nullptr);
struct GrowLevelPromptResult {
    bool accepted = false;
    int width = 30;
    int height = 17;
};
GrowLevelPromptResult RunGrowLevelPrompt(SDL_Window* win, SDL_Renderer* ren, int currentW, int currentH, bool allowShrink, SDL_Texture* background);

unsigned short normalizeTileIdForSave(unsigned short id) {
    // Legacy/runtime empty tile convention is 2; saving 0 can cause bad loads/render fallbacks.
    if (id == 0) return 2;
    return id;
}

std::string writeLocalLevelFile(const std::vector<unsigned short>& rowMajorGrid, int w, int h,
                                const std::string& targetPath = "",
                                const std::vector<ObjectInstance>& objects = {}, const LevelMeta& config = {},
                                std::string* upgradeBackup = nullptr) {
    if (w <= 0 || h <= 0) return {};
    if ((int)rowMajorGrid.size() != w * h) return {};
    // DFLVL4 adds level configuration while retaining exact row-major tile IDs.
    bool wrapX = config.wrapX;
    bool wrapY = config.wrapY;
    for (const auto& obj : objects) {
        if (obj.id == "62") wrapX = true;
        if (obj.id == "63") wrapY = true;
    }
    int levelId = config.levelId;
    if (levelId <= 0 && !targetPath.empty()) {
        const std::string stem = std::filesystem::path(targetPath).stem().string();
        int start = -1;
        int len = 0;
        for (int i = 0; i < (int)stem.size();) {
            if (!std::isdigit((unsigned char)stem[i])) {
                ++i;
                continue;
            }
            const int s = i;
            while (i < (int)stem.size() && std::isdigit((unsigned char)stem[i])) ++i;
            start = s;
            len = i - s;
        }
        if (start >= 0) {
            levelId = std::atoi(stem.substr((size_t)start, (size_t)len).c_str());
        }
    }
    LevelMeta fileConfig = config;
    fileConfig.levelId = levelId;
    fileConfig.wrapX = wrapX;
    fileConfig.wrapY = wrapY;
    TileMap saveMap;
    saveMap.w = w;
    saveMap.h = h;
    saveMap.tileIds = rowMajorGrid;
    for (auto& tile : saveMap.tileIds) tile = normalizeTileIdForSave(tile);
    const std::string data = SerializeLevelBNNLVL(saveMap, objects, fileConfig);
    if (data.empty()) return {};

    std::filesystem::path outPath;
    if (!targetPath.empty()) {
        outPath = std::filesystem::path(targetPath);
        std::error_code dirEc;
        std::filesystem::create_directories(outPath.parent_path(), dirEc);
    } else {
        const std::string dir = localLevelsFolderPath();
        const long long ts = (long long)std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        outPath = std::filesystem::path(dir) / ("local_" + std::to_string(ts) + ".bin");
        // Rare collision guard.
        for (int attempt = 0; attempt < 1000 && std::filesystem::exists(outPath); ++attempt) {
            outPath = std::filesystem::path(dir) / ("local_" + std::to_string(ts + attempt + 1) + ".bin");
        }
    }
    // All rewrite paths, including Resize, protect old sources before upgrading.
    if ((LevelNeedsUpgrade(config) || (!config.legacyEncoding && config.formatVersion != LevelFormatForMeta(config))) && std::filesystem::exists(outPath)) {
        std::string localBackup, error;
        std::string& backup = upgradeBackup ? *upgradeBackup : localBackup;
        if (backup.empty() && !LocalLevelEdits::backupForUpgrade(outPath.string(), backup, error)) return {};
    }
    const std::filesystem::path tmpPath = outPath.string() + ".tmp";

    {
        std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) return {};
        out << data;
        out.flush();
        if (!out.good()) return {};
    }

    if (!LocalLevelEdits::replaceFile(tmpPath.string(), outPath.string())) return {};
    ClearLocalLevelVerification(outPath.string());
    return outPath.string();
}

struct NewLevelPromptResult {
    bool accepted = false;
    std::string name = "new_level";
    int width = 30;
    int height = 17;
};

std::string buildNamedLocalLevelPath(const std::string& name) {
    const std::string dir = localLevelsFolderPath();
    const std::string base = sanitizeFilePart(name.empty() ? "new_level" : name);
    std::filesystem::path out = std::filesystem::path(dir) / (base + ".bin");
    for (int attempt = 1; std::filesystem::exists(out) && attempt < 10000; ++attempt) {
        out = std::filesystem::path(dir) / (base + "_" + std::to_string(attempt) + ".bin");
    }
    return out.string();
}

NewLevelPromptResult RunNewLevelPrompt(SDL_Window* win, SDL_Renderer* ren) {
    ModalBackdrop promptBlur;
    if(UnifiedMenu::enabled())promptBlur.captureCurrent(ren,ModalBackdrop::Profile::GlassButtons,true);
    EditorCanvas canvas(ren);
    ScopedTextScale logicalText(1.f);
    const int menuPad=UiScale::preferences.menu;
    const auto menuScript = MenuScript::view(ReadTextFile("assets/menus/editornew.menu"));

    NewLevelPromptResult out;
    bool running = true;
    int selectedRow = 0; // 0 name, 1 width, 2 height, 3 create, 4 cancel
    bool promptTextInputActive = false;
    auto setPromptTextInput = [&](bool active, int winW = 0, int winH = 0, const SDL_Rect* focusRect = nullptr) {
        if (active == promptTextInputActive) {
            if (active && focusRect) {
                SDL_Rect textInputArea = canvas.windowRect(*focusRect);
                SDL_SetTextInputArea(win, &textInputArea, 0);
            }
#if defined(__ANDROID__)
            if (active) {
                if (winW <= 0 || winH <= 0) getWindowSizeInPixelsCompat(win, winW, winH);
                if (focusRect) {
                    ShowAndroidSoftKeyboard(
                        canvas.windowRect(*focusRect).x,
                        canvas.windowRect(*focusRect).y,
                        canvas.windowRect(*focusRect).w,
                        canvas.windowRect(*focusRect).h);
                }
            }
#endif
            return;
        }
        promptTextInputActive = active;
        if (active) {
            SDL_StartTextInput(win);
            if (focusRect) {
                SDL_Rect textInputArea = canvas.windowRect(*focusRect);
                SDL_SetTextInputArea(win, &textInputArea, 0);
            }
#if defined(__ANDROID__)
            if (winW <= 0 || winH <= 0) getWindowSizeInPixelsCompat(win, winW, winH);
            if (focusRect) {
                ShowAndroidSoftKeyboard(
                    focusRect->x,
                    focusRect->y,
                    std::max(1, focusRect->w),
                    std::max(1, focusRect->h));
            } else {
                ShowAndroidSoftKeyboard(0, 0, std::max(1, winW), std::max(1, winH));
            }
#endif
        } else {
            SDL_SetTextInputArea(win, nullptr, 0);
            SDL_StopTextInput(win);
#if defined(__ANDROID__)
            HideAndroidSoftKeyboard();
#endif
        }
    };
    auto setSelectedRow = [&](int row, int winW = 0, int winH = 0, const SDL_Rect* nameFocusRect = nullptr) {
        selectedRow = std::clamp(row, 0, 4);
        setPromptTextInput(selectedRow == 0, winW, winH, nameFocusRect);
    };
    // Keep the name row selected for keyboard/controller navigation, but do not
    // immediately enter text-editing mode.  On touch platforms starting text
    // input also opens the on-screen keyboard, which otherwise covered this
    // dialog as soon as it appeared.  Tapping the name row (or navigating back
    // to it later) explicitly starts text input.
    auto clampSize = [](int v) { return std::clamp(v, 5, 400); };
    auto trimSpaces = [](std::string s) {
        while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(s.begin());
        while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
        return s;
    };
    auto isTextInputEventType = [](Uint32 t) -> bool {
        if (t == SDL_TEXTINPUT) return true;
#if defined(SDL_EVENT_TEXT_INPUT)
        if (t == SDL_EVENT_TEXT_INPUT) return true;
#endif
        return false;
    };
    auto isKeyDownEventType = [](Uint32 t) -> bool {
        if (t == SDL_KEYDOWN) return true;
#if defined(SDL_EVENT_KEY_DOWN)
        if (t == SDL_EVENT_KEY_DOWN) return true;
#endif
        return false;
    };
    auto isFingerDownEventType = [](Uint32 t) -> bool {
        if (t == SDL_FINGERDOWN) return true;
#if defined(SDL_EVENT_FINGER_DOWN)
        if (t == SDL_EVENT_FINGER_DOWN) return true;
#endif
        return false;
    };

    while (running) {
        int winW = 0, winH = 0;
        getWindowSizeInPixelsCompat(win, winW, winH);
        const auto fixed=UiScale::fixedWindow(winW,winH,int(menuScript.number("panel_width")),int(menuScript.number("panel_height")),
            1.f,UiScale::multiplier(UiScale::preferences.percent),UiScale::preferences.edge+12,menuPad);
        const float scale=fixed.contentScale;
        SDL_SetRenderScale(ren,scale,scale);
        winW=std::max(1,int(winW/scale));winH=std::max(1,int(winH/scale));
        SDL_Rect panel{winW / 2 - (int)menuScript.number("panel_width") / 2, winH / 2 - (int)menuScript.number("panel_height") / 2, (int)menuScript.number("panel_width"), (int)menuScript.number("panel_height")};
        SDL_Rect rowName{panel.x + 20, panel.y + 56, panel.w - 40, 38};
        SDL_Rect rowW{panel.x + 20, panel.y + 106, panel.w - 40, 38};
        SDL_Rect rowH{panel.x + 20, panel.y + 156, panel.w - 40, 38};
        SDL_Rect rowWMinus{rowW.x + rowW.w - 96, rowW.y + 5, 40, rowW.h - 10};
        SDL_Rect rowWPlus{rowW.x + rowW.w - 46, rowW.y + 5, 40, rowW.h - 10};
        SDL_Rect rowHMinus{rowH.x + rowH.w - 96, rowH.y + 5, 40, rowH.h - 10};
        SDL_Rect rowHPlus{rowH.x + rowH.w - 46, rowH.y + 5, 40, rowH.h - 10};
        SDL_Rect createBtn{panel.x + 80, panel.y + 242, 150, 42};
        SDL_Rect cancelBtn{panel.x + 290, panel.y + 242, 150, 42};
        if (promptTextInputActive) setPromptTextInput(true, winW, winH, &rowName);
        auto handlePointerDown = [&](int px, int py) {
            SDL_Point pt{px, py};
            auto inPadded = [&](const SDL_Rect& r, int pad = 10) -> bool {
                SDL_Rect rr{r.x - pad, r.y - pad, r.w + pad * 2, r.h + pad * 2};
                return SDL_PointInRect(&pt, &rr);
            };
            if (inPadded(rowWMinus, 12)) { setSelectedRow(1, winW, winH); out.width = clampSize(out.width - 1); return; }
            if (inPadded(rowWPlus, 12)) { setSelectedRow(1, winW, winH); out.width = clampSize(out.width + 1); return; }
            if (inPadded(rowHMinus, 12)) { setSelectedRow(2, winW, winH); out.height = clampSize(out.height - 1); return; }
            if (inPadded(rowHPlus, 12)) { setSelectedRow(2, winW, winH); out.height = clampSize(out.height + 1); return; }
            if (inPadded(rowName, 14)) { setSelectedRow(0, winW, winH, &rowName); return; }
            if (inPadded(rowW, 10)) { setSelectedRow(1, winW, winH); return; }
            if (inPadded(rowH, 10)) { setSelectedRow(2, winW, winH); return; }
            if (inPadded(createBtn, 10)) {
                setSelectedRow(3, winW, winH);
                out.name = trimSpaces(out.name);
                if (out.name.empty()) out.name = "new_level";
                out.accepted = true;
                running = false;
                return;
            }
            if (inPadded(cancelBtn, 10)) {
                setSelectedRow(4, winW, winH);
                running = false;
            }
        };

        SDL_Event e;
        while (IosAppSleep::pollEvent(&e)) {
            canvas.mouseEvent(e);
            if (e.type == SDL_QUIT) { running = false; break; }
            if (isTextInputEventType(e.type) && selectedRow == 0) {
                if (out.name.size() < 48) {
                    out.name += e.text.text;
                }
                continue;
            }
            if(e.type==SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const auto button=e.gbutton.button;
                if(button==SDL_GAMEPAD_BUTTON_EAST||button==SDL_GAMEPAD_BUTTON_BACK){running=false;break;}
                if(button==SDL_GAMEPAD_BUTTON_DPAD_UP)setSelectedRow((selectedRow+4)%5,winW,winH,&rowName);
                else if(button==SDL_GAMEPAD_BUTTON_DPAD_DOWN)setSelectedRow((selectedRow+1)%5,winW,winH,&rowName);
                else if((selectedRow==1||selectedRow==2)&&(button==SDL_GAMEPAD_BUTTON_DPAD_LEFT||button==SDL_GAMEPAD_BUTTON_DPAD_RIGHT)){
                    int& value=selectedRow==1?out.width:out.height;
                    value=clampSize(value+(button==SDL_GAMEPAD_BUTTON_DPAD_RIGHT?1:-1));
                }else if(button==SDL_GAMEPAD_BUTTON_SOUTH||button==SDL_GAMEPAD_BUTTON_START){
                    UiClickRelease::request();
                    if(selectedRow==3){out.name=trimSpaces(out.name);if(out.name.empty())out.name="new_level";out.accepted=true;running=false;}
                    else if(selectedRow==4)running=false;
                    else setSelectedRow((selectedRow+1)%5,winW,winH,&rowName);
                }
                continue;
            }
            if (isKeyDownEventType(e.type) && e.key.repeat == 0) {
                if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) {
                    running = false;
                    break;
                }
                if (e.key.key == SDLK_UP) {
                    setSelectedRow((selectedRow + 4) % 5, winW, winH, &rowName);
                    continue;
                }
                if (e.key.key == SDLK_DOWN || e.key.key == SDLK_TAB) {
                    setSelectedRow((selectedRow + 1) % 5, winW, winH, &rowName);
                    continue;
                }
                if ((e.key.key == SDLK_BACKSPACE || e.key.key == SDLK_DELETE) && selectedRow == 0) {
                    if (!out.name.empty()) out.name.pop_back();
                    continue;
                }
                if (selectedRow == 1 || selectedRow == 2) {
                    int& v = (selectedRow == 1) ? out.width : out.height;
                    const int step = (e.key.key == SDLK_PAGEUP || e.key.key == SDLK_PAGEDOWN) ? 10 : 1;
                    if (e.key.key == SDLK_LEFT || e.key.key == SDLK_MINUS || e.key.key == SDLK_KP_MINUS || e.key.key == SDLK_PAGEDOWN) {
                        v = clampSize(v - step);
                        continue;
                    }
                    if (e.key.key == SDLK_RIGHT || e.key.key == SDLK_EQUALS || e.key.key == SDLK_PLUS || e.key.key == SDLK_KP_PLUS || e.key.key == SDLK_PAGEUP) {
                        v = clampSize(v + step);
                        continue;
                    }
                }
                if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) {
                    if (selectedRow == 3) {
                        out.name = trimSpaces(out.name);
                        if (out.name.empty()) out.name = "new_level";
                        out.accepted = true;
                        running = false;
                    } else if (selectedRow == 4) {
                        running = false;
                    } else {
                        setSelectedRow((selectedRow + 1) % 5, winW, winH, &rowName);
                    }
                    continue;
                }
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                handlePointerDown((int)e.button.x, (int)e.button.y);
            }
            if (isFingerDownEventType(e.type)) {
                const int tx = (int)std::lround(e.tfinger.x * winW);
                const int ty = (int)std::lround(e.tfinger.y * winH);
                handlePointerDown(tx, ty);
            }
            if (e.type == SDL_MOUSEWHEEL) {
                if (selectedRow == 1) out.width = clampSize(out.width + e.wheel.y);
                if (selectedRow == 2) out.height = clampSize(out.height + e.wheel.y);
            }
        }

        SDL_SetRenderScale(ren,1,1);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if(UnifiedMenu::enabled())promptBlur.drawOriginal(ren);
        UnifiedMenu::ScopedSkin promptSkin(ren,&promptBlur);
        const auto outer=fixed.frame;
        if (!UnifiedMenu::enabled()) {
        SDL_SetRenderDrawColor(ren, 30, 34, 44, 255);
        SDL_RenderFillRect(ren, &outer);
        SDL_SetRenderDrawColor(ren, 200, 210, 230, 255);
        SDL_RenderDrawRect(ren, &outer);
        }
        SDL_SetRenderScale(ren,scale,scale);
        DrawGameText(ren, panel.x + 20, panel.y + 20, 3, menuScript.title);

        auto drawRow = [&](const SDL_Rect& r, bool selected, const std::string& text) {
            if (UnifiedMenu::enabled()) {
                UnifiedMenu::button(ren,r,selected,false,255,false);
                UnifiedMenu::label(ren,r,r.x==rowName.x&&r.y==rowName.y?UnifiedMenu::Icon::Edit:UnifiedMenu::Icon::Grid,text,2,255,true);
                return;
            }
            SDL_SetRenderDrawColor(ren, selected ? 68 : 50, selected ? 98 : 72, selected ? 158 : 108, 255);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawColor(ren, 220, 225, 235, 255);
            SDL_RenderDrawRect(ren, &r);
            DrawGameText(ren, r.x + 10, r.y + 10, 2, text);
        };
        auto drawAdjustButton = [&](const SDL_Rect& r, const char* label) {
            if (UnifiedMenu::enabled()) {
                UnifiedMenu::button(ren,r,false,false,255,false);
                UnifiedMenu::label(ren,r,*label=='+'?UnifiedMenu::Icon::Plus:UnifiedMenu::Icon::Minus,label);
                return;
            }
            SDL_SetRenderDrawColor(ren, 44, 60, 92, 255);
            SDL_RenderFillRect(ren, &r);
            SDL_SetRenderDrawColor(ren, 220, 225, 235, 255);
            SDL_RenderDrawRect(ren, &r);
            DrawGameText(ren, r.x + 12, r.y + 6, 2, label);
        };
        drawRow(rowName, selectedRow == 0, std::string(menuScript.text("name")) + out.name);
        drawRow(rowW, selectedRow == 1, std::string(menuScript.text("width")) + std::to_string(out.width));
        drawRow(rowH, selectedRow == 2, std::string(menuScript.text("height")) + std::to_string(out.height));
        drawAdjustButton(rowWMinus, "-");
        drawAdjustButton(rowWPlus, "+");
        drawAdjustButton(rowHMinus, "-");
        drawAdjustButton(rowHPlus, "+");

        if (UnifiedMenu::enabled()) {
            UnifiedMenu::button(ren,createBtn,selectedRow==3,false,255,false);
            UnifiedMenu::label(ren,createBtn,UnifiedMenu::Icon::Plus,menuScript.control("create").label);
            UnifiedMenu::button(ren,cancelBtn,selectedRow==4,true,255,false);
            UnifiedMenu::label(ren,cancelBtn,UnifiedMenu::Icon::Close,menuScript.control("cancel").label);
        } else {
        SDL_SetRenderDrawColor(ren, selectedRow == 3 ? 70 : 55, selectedRow == 3 ? 110 : 85, selectedRow == 3 ? 90 : 65, 255);
        SDL_RenderFillRect(ren, &createBtn);
        SDL_SetRenderDrawColor(ren, 205, 235, 210, 255);
        SDL_RenderDrawRect(ren, &createBtn);
        DrawGameText(ren, createBtn.x + 38, createBtn.y + 12, 2, menuScript.control("create").label);

        SDL_SetRenderDrawColor(ren, selectedRow == 4 ? 110 : 80, selectedRow == 4 ? 70 : 55, selectedRow == 4 ? 90 : 70, 255);
        SDL_RenderFillRect(ren, &cancelBtn);
        SDL_SetRenderDrawColor(ren, 235, 205, 210, 255);
        SDL_RenderDrawRect(ren, &cancelBtn);
        DrawGameText(ren, cancelBtn.x + 38, cancelBtn.y + 12, 2, menuScript.control("cancel").label);
        }
        DrawGameText(ren, panel.x + 20, panel.y + panel.h - 24, 2, menuScript.text("instructions"));

        AudioSystem::pumpEventSfx();
        SDL_RenderPresent(ren); IosAppSleep::framePresented();
        SDL_Delay(16);
    }

    setPromptTextInput(false);
    return out;
}

class EditorSkin {
    SDL_Texture* texture = nullptr;
    std::unordered_map<std::string, Frame> frames;
public:
    explicit EditorSkin(SDL_Renderer* ren) {
        if (UnifiedMenu::enabled()) return;
        texture = loadTextureSafe(ren, "assets/Sheets/DF_Menus-uhd.png");
        frames = loadPlistFrames("assets/Sheets/DF_Menus-uhd.plist");
        if (texture) SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    }
    ~EditorSkin() { if (texture) SDL_DestroyTexture(texture); }
    void draw(SDL_Renderer* ren, const SDL_Rect& rect, bool active = false, bool panel = false) {
        if (UnifiedMenu::enabled()) {
            if (!panel) UnifiedMenu::button(ren,rect,active,false,255,false);
            return;
        }
        auto frame = frames.find(panel ? "window" : "button_genreaic");
        if (!texture || frame == frames.end()) { SDL_RenderFillRect(ren, &rect); return; }
        const auto& f = frame->second;
        const Uint8 tint = panel || active ? 255 : 195;
        SDL_SetTextureColorMod(texture, tint, tint, tint);
        if (f.rotated) renderFrame(ren, texture, f, rect);
        else {
            const SDL_FRect src{(float)f.rect.x, (float)f.rect.y, (float)f.rect.w, (float)f.rect.h};
            const SDL_FRect dst{(float)rect.x, (float)rect.y, (float)rect.w, (float)rect.h};
            const float border = panel ? 56.0f : 6.0f;
            SDL_RenderTexture9Grid(ren, texture, &src, border, border, border, border,
                std::min(1.0f, std::min(rect.w, rect.h) / (border * 2)), &dst);
        }
        SDL_SetTextureColorMod(texture, 255, 255, 255);
    }
};

bool RunLevelConfigMenu(SDL_Window* win, SDL_Renderer* ren, LevelMeta& config) {
    ModalBackdrop configBlur;
    if(UnifiedMenu::enabled())configBlur.captureCurrent(ren,ModalBackdrop::Profile::GlassButtons,true);
    ScopedTextScale logicalText(1.f);
    const auto menuScript = MenuScript::view(ReadTextFile("assets/menus/editorconfig.menu"));

    LevelMeta draft = config;
    EditorSkin skin(ren);
    int selected = 0;
    bool running = true, applied = false, touching = false;
    SDL_FingerID finger = 0;
    SDL_Texture* savedTarget = SDL_GetRenderTarget(ren);
    int savedW = 0, savedH = 0;
    SDL_RendererLogicalPresentation savedPresentation;
    SDL_GetRenderLogicalPresentation(ren, &savedW, &savedH, &savedPresentation);
    SDL_SetRenderTarget(ren, nullptr);
    SDL_SetRenderLogicalPresentation(ren, 640, 480, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    SDL_SetRenderViewport(ren, nullptr);
    SDL_SetRenderClipRect(ren, nullptr);
    SDL_SetRenderScale(ren, 1.0f, 1.0f);
    constexpr int settingCount = 5, rowCount = settingCount + 2;
    const SDL_Rect baseRows[rowCount] = {{80, 76, 480, 48}, {80, 130, 480, 48}, {80, 184, 480, 48},
        {80, 238, 480, 48}, {80, 292, 480, 48}, {80, 386, 232, 50}, {328, 386, 232, 50}};
    const auto fixed=UiScale::fixedWindow(640,480,544,448,1.f,UiScale::multiplier(UiScale::preferences.percent),UiScale::preferences.edge,UiScale::preferences.menu);
    const float scale=fixed.contentScale;
    auto transform=[&](SDL_Rect r) {return SDL_Rect{int(320+(r.x-320)*scale),int(240+(r.y-240)*scale),std::max(1,int(r.w*scale)),std::max(1,int(r.h*scale))};};
    SDL_Rect rows[rowCount]; for(int n=0;n<rowCount;++n) rows[n]=transform(baseRows[n]);
    ScopedTextScale configText(scale);
    auto adjust = [&](int row, int direction) {
        int* value = row == 0 ? &draft.world : (row == 1 ? &draft.area : &draft.time);
        const int maximum = row == 0 ? 7 : (row == 1 ? 3 : 4);
        if (row < 3) *value = (*value + direction + maximum + 1) % (maximum + 1);
        else if (row == 3) draft.bouncyTile12 = !draft.bouncyTile12;
        else if (row == 4) draft.useInDevelopmentFeatures = !draft.useInDevelopmentFeatures;
    };
    auto activate = [&](int row, int direction) {
        selected = row;
        if (row < settingCount) adjust(row, direction);
        else { applied = row == settingCount; running = false; }
    };
    while (running) {
        SDL_Event e;
        while (IosAppSleep::pollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) { SDL_PushEvent(&e); running = false; break; }
            if (e.type == SDL_EVENT_KEY_DOWN) {
                const auto key = e.key.key;
                if (key == SDLK_ESCAPE || key == SDLK_AC_BACK) { running = false; break; }
                if (key == SDLK_UP) selected = (selected + rowCount - 1) % rowCount;
                if (key == SDLK_DOWN || key == SDLK_TAB) selected = (selected + 1) % rowCount;
                if (key == SDLK_LEFT || key == SDLK_RIGHT) {
                    if (selected < settingCount) adjust(selected, key == SDLK_LEFT ? -1 : 1);
                    else selected = selected == settingCount ? settingCount + 1 : settingCount;
                }
                if (!e.key.repeat && (key == SDLK_RETURN || key == SDLK_KP_ENTER || key == SDLK_SPACE)) activate(selected, 1);
            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const auto button = e.gbutton.button;
                if (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_BACK) { running = false; break; }
                if (button == SDL_GAMEPAD_BUTTON_DPAD_UP) selected = (selected + rowCount - 1) % rowCount;
                if (button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) selected = (selected + 1) % rowCount;
                if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
                    if (selected < settingCount) adjust(selected, button == SDL_GAMEPAD_BUTTON_DPAD_LEFT ? -1 : 1);
                    else selected = selected == settingCount ? settingCount + 1 : settingCount;
                }
                if (button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_START) activate(selected, 1);
            }
            int winW = 0, winH = 0, x = 0, y = 0;
            SDL_GetWindowSize(win, &winW, &winH);
            bool clicked = false;
            if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID)
                clicked = windowToGamePoint((int)e.button.x, (int)e.button.y, winW, winH, 640, 480, x, y);
            if (e.type == SDL_EVENT_FINGER_DOWN && !touching) { touching = true; finger = e.tfinger.fingerID; }
            if (touching && e.type == SDL_EVENT_FINGER_UP && e.tfinger.fingerID == finger) {
                touching = false;
                clicked = windowToGamePoint((int)(e.tfinger.x * winW), (int)(e.tfinger.y * winH), winW, winH, 640, 480, x, y);
            }
            if (e.type == SDL_EVENT_FINGER_CANCELED || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) touching = false;
            if (clicked) {
                SDL_Point point{x, y};
                for (int row = 0; row < rowCount; ++row) if (SDL_PointInRect(&point, &rows[row])) {
                    activate(row, row < 3 && x < rows[row].x + 70 ? -1 : 1);
                    break;
                }
            }
        }
        SDL_SetRenderDrawColor(ren, 20, 29, 42, 255);
        SDL_RenderClear(ren);
        if(UnifiedMenu::enabled())configBlur.drawOriginal(ren);
        UnifiedMenu::ScopedSkin configSkin(ren,&configBlur);
        skin.draw(ren,fixed.frame,false,true);
        DrawGameText(ren, 320 - MeasureTextWidth(3, menuScript.title) / 2, transform({0,24,1,1}).y, 3, menuScript.title);
        const int values[] = {draft.world, draft.area, draft.time};
        const char* names[] = {menuScript.text("world").c_str(), menuScript.text("area").c_str(), menuScript.text("time").c_str()};
        for (int row = 0; row < rowCount; ++row) {
            SDL_SetRenderDrawColor(ren, selected == row ? 65 : 39, selected == row ? 96 : 59, selected == row ? 130 : 82, 255);
            skin.draw(ren, rows[row], selected == row);
            SDL_SetRenderDrawColor(ren, selected == row ? 230 : 130, 205, 235, 255);
            if (!UnifiedMenu::enabled()) SDL_RenderRect(ren, &rows[row]);
            const bool toggleOn = row == 3 ? draft.bouncyTile12 : LevelAllowsInDevelopmentFeatures(draft);
            const std::string label = row < 3 ? std::string(names[row]) + ": " + (values[row] ? std::to_string(values[row]) : menuScript.text("auto")) :
                row < settingCount ? menuScript.text(row == 3 ? "bounce" : "in_development") + (toggleOn ? "ON" : "OFF") :
                menuScript.control(row == settingCount ? "apply" : "cancel").label;
            if (UnifiedMenu::enabled() && row>=3) UnifiedMenu::label(ren,rows[row],
                row < settingCount ? (toggleOn ? UnifiedMenu::Icon::ToggleOn : UnifiedMenu::Icon::ToggleOff) :
                    row == settingCount ? UnifiedMenu::Icon::Check : UnifiedMenu::Icon::Close,label);
            else DrawGameText(ren, rows[row].x + (rows[row].w - MeasureTextWidth(2, label)) / 2, rows[row].y + (rows[row].h-MeasureTextHeight(2))/2, 2, label);
            if (row < 3) {
                if(UnifiedMenu::enabled()) {
                    UnifiedMenu::icon(ren,UnifiedMenu::Icon::Minus,SDL_Rect{rows[row].x+12,rows[row].y+8,28,28},UnifiedMenu::buttonInk(UnifiedMenu::Icon::Minus));
                    UnifiedMenu::icon(ren,UnifiedMenu::Icon::Plus,SDL_Rect{rows[row].x+rows[row].w-40,rows[row].y+8,28,28},UnifiedMenu::buttonInk(UnifiedMenu::Icon::Plus));
                } else {
                    DrawGameText(ren, rows[row].x + 20, rows[row].y + (rows[row].h-MeasureTextHeight(2))/2, 2, "-");
                    DrawGameText(ren, rows[row].x + rows[row].w - 32, rows[row].y + (rows[row].h-MeasureTextHeight(2))/2, 2, "+");
                }
            }
        }
        const std::string versionLabel = menuScript.text("game_version") +
            (LevelAllowsInDevelopmentFeatures(draft) ? std::string(LevelRequiredGameVersion(draft)) + " (in development)" : menuScript.text("stable_compatibility"));
        DrawGameText(ren, transform({80,348,1,1}).x, transform({80,348,1,1}).y, 1, versionLabel);
        DrawGameText(ren, transform({80,366,1,1}).x, transform({80,366,1,1}).y, 1, menuScript.text("instructions"));
        AudioSystem::pumpEventSfx();
        SDL_RenderPresent(ren); IosAppSleep::framePresented();
        SDL_Delay(16);
    }
    SDL_SetRenderLogicalPresentation(ren, savedW, savedH, savedPresentation);
    SDL_SetRenderTarget(ren, savedTarget);
    if (applied) config = draft;
    return applied;
}


std::string RunLocalLevelEditor(SDL_Window* win, SDL_Renderer* ren, const std::string& initialPath = "",
                                const std::string& newLevelName = "", int newLevelW = -1, int newLevelH = -1, bool* playRequested = nullptr,
                                bool androidPauseButtonEnabled = true) {
    CancelNativeTextOverlay(ren);
    EditorCanvas canvas(ren);
    PauseUiIcons editorIcons(ren);
    struct EditorMusicGuard {
        EditorMusicGuard() { AudioSystem::setEditorActive(true); }
        ~EditorMusicGuard() { AudioSystem::setEditorActive(false); }
    } editorMusic;
    if (playRequested) *playRequested = false;
    const auto menuScript = MenuScript::view(ReadTextFile("assets/menus/editor.menu"));
    const auto pauseIds = menuScript.ordered({"resume", "save_resume", "exit", "save_exit"});

    constexpr int kEditorTileSize = 32;
    int gridW = (newLevelW > 0) ? std::clamp(newLevelW, 5, 400) : 30;
    int gridH = (newLevelH > 0) ? std::clamp(newLevelH, 5, 400) : 17;
    std::vector<unsigned short> grid((size_t)gridW * (size_t)gridH, 2);
    std::vector<ObjectInstance> placedObjects;
    LevelMeta editorConfig;
    editorConfig.world = editorConfig.area = editorConfig.time = 1;

    if (!initialPath.empty()) {
        TileMap loadedMap;
        std::vector<ObjectInstance> loadedObjects;
        LevelMeta loadedMeta;
        if (loadLevelBNNLVL(initialPath, loadedMap, loadedObjects, loadedMeta) && loadedMap.w > 0 && loadedMap.h > 0) {
            gridW = loadedMap.w;
            gridH = loadedMap.h;
            grid = loadedMap.tileIds;
            placedObjects = loadedObjects;
            editorConfig = loadedMeta;
        } else {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Level editor", levelLoadErrorMessage(lastLevelLoadError()), win);
            return {};
        }
    } else {
        for (int x = 0; x < gridW; ++x) grid[(gridH - 1) * gridW + x] = 1;
        const int spawnX = 3;
        const int spawnY = std::max(0, gridH - 4);
        grid[spawnY * gridW + spawnX] = 28;
    }

    const std::vector<unsigned short> palette{
        2, 7, 12, 13,
        14, 15, 16, 17, 18, 19, 20,
        24, 29, 30, 41, TileIds::CyclingBlock, 49,
        51, 52, 53, 54, 55, 68,
        83, 84, 85, 86, 87, 88,
        28, TileIds::BossBarrier
    };
    std::unordered_map<int, std::string> objectTypeById;
    const std::vector<int> objectPalette = loadEditorObjectPalette(objectTypeById);
    int selectedPalette = 1;
    int selectedObjectPalette = 0;
    int tilePaletteScroll = 0;
    int objectPaletteScroll = 0;
    bool objectMode = false;
    bool running = true;
    const Uint64 inputBlockUntilTicks = SDL_GetTicks() + 1000;
    bool paused = false;
    ModalBackdrop editorPauseBlur;
    ModalBackdrop editorTouchBlur,editorControlBlur;
    Uint64 lastEditorControlBlur=0;
    const bool showTouchPauseButton = TouchPauseButton::enabled(androidPauseButtonEnabled);
    SDL_Texture* editorPauseScene = nullptr;
    int pauseSceneW=0,pauseSceneH=0;
    int pauseSel = 0; // Resume, Save & Resume, Save & Exit, Exit
    std::string savedPath;
    std::string saveTargetPath = initialPath.empty() ? buildNamedLocalLevelPath(newLevelName) : initialPath;
    std::string statusText;
    Uint64 statusUntil = 0;
    SDL_FingerID activeEditorFinger = 0;
    bool editorFingerActive = false;
    bool fingerPainting = false;
    bool fingerPaletteScroll = false;
    bool fingerPaletteMoved = false;
    int fingerPaletteLastY = 0;
    float fingerPaletteScrollAccum = 0.0f;
    int activeLayer = 0;
    int brushSize = 1;
    bool configureObjects = false;
    bool touchPanMode = false;
    bool touchEraseMode = false;
    enum class ObjectTool { Paint, Select, Move };
    ObjectTool objectTool = ObjectTool::Paint;
    EditorObjects::Selection selection;
    bool objectGesture = false, objectGestureTouch = false;
    SDL_FingerID objectGestureFinger = 0;
    SDL_Point gestureStart{}, gestureEnd{};
    auto status = [&](const std::string& message) {
        statusText = message; statusUntil = SDL_GetTicks() + 3000;
    };
    auto resetObjectTool = [&]() {
        selection.clear(); objectGesture = false; objectTool = ObjectTool::Paint;
    };
    auto setObjectTool = [&](ObjectTool tool) {
        objectMode = true;
        configureObjects = touchPanMode = touchEraseMode = false;
        editorFingerActive = fingerPainting = fingerPaletteScroll = false;
        objectGesture = false;
        objectTool = tool;
    };
    auto deleteSelection = [&]() {
        EditorObjects::eraseSelected(placedObjects, selection);
        objectGesture = false;
        status("SELECTED OBJECTS DELETED");
    };
    auto moveSelection = [&](int dx, int dy) {
        if (!dx && !dy) return;
        if (!EditorObjects::transform(placedObjects, selection, dx, dy, gridW, gridH))
            status("MOVE BLOCKED: BOUNDS OR OCCUPIED CELL");
    };
    auto toggleTouchPanMode = [&]() {
        touchPanMode = !touchPanMode;
        if (touchPanMode) { resetObjectTool(); touchEraseMode = false; configureObjects = false; }
    };
    auto toggleTouchEraseMode = [&]() {
        if (!selection.empty()) { deleteSelection(); return; }
        resetObjectTool();
        touchEraseMode = !touchEraseMode;
        if (touchEraseMode) { touchPanMode = false; configureObjects = false; }
    };
    bool fingerGridPanning = false;
    float fingerGridLastX = 0.0f;
    float fingerGridLastY = 0.0f;
    float fingerGridViewX = 0.0f;
    float fingerGridViewY = 0.0f;
    int viewX = 0;
    int viewY = 0;
    int editorZoomPercent = 100;
    bool middlePanning = false;
    int lastPanMouseX = 0;
    int lastPanMouseY = 0;
    EditorSkin skin(ren);
    ButtonAnimations editorAnimations;
    auto snapshot = [&]() {
        std::string content(reinterpret_cast<const char*>(grid.data()), grid.size() * sizeof(grid[0]));
        return content + SerializeLevelMetaHeader(editorConfig) + SerializeLevelObjects(placedObjects);
    };
    bool upgradePending = !initialPath.empty() && LevelNeedsUpgrade(editorConfig);
    std::string upgradeBackup;
    if (upgradePending) { statusText = "OLD LEVEL - UPGRADE ON SAVE"; statusUntil = SDL_GetTicks() + 5000; }
    std::string savedSnapshot = initialPath.empty() || upgradePending ? std::string() : snapshot();
    Uint64 nextAutosave = SDL_GetTicks() + 15000;
    auto saveEditor = [&](bool exitAfter, bool automatic = false) {
        if (upgradePending && upgradeBackup.empty()) {
            std::string error;
            if (!LocalLevelEdits::backupForUpgrade(saveTargetPath, upgradeBackup, error)) {
                statusText = "UPGRADE BACKUP FAILED - RETRY"; statusUntil = SDL_GetTicks() + 5000; return false;
            }
        }
        const bool upgrading = upgradePending;
        const std::string path = writeLocalLevelFile(grid, gridW, gridH, saveTargetPath, placedObjects, editorConfig, &upgradeBackup);
        if (path.empty()) { statusText = "SAVE FAILED - RETRY IN MENU"; statusUntil = SDL_GetTicks() + 5000; return false; }
        saveTargetPath = savedPath = path;
        upgradePending = false;
        editorConfig.formatVersion = LevelFormatForMeta(editorConfig);
        editorConfig.legacyEncoding = false;
        savedSnapshot = snapshot();
        nextAutosave = SDL_GetTicks() + 15000;
        statusText = upgrading ? "UPGRADED - BACKUP SAVED" : (automatic ? "AUTO SAVED" : "SAVED");
        statusUntil = SDL_GetTicks() + 2500;
        editorFingerActive = fingerPainting = fingerPaletteScroll = fingerGridPanning = middlePanning = false;
        if (exitAfter) running = false;
        return true;
    };
    IosAppSleep::Hook editorSleep([&](bool asleep) {
        if (asleep) {
            if (snapshot() != savedSnapshot) saveEditor(false, true);
            paused = true;
            editorFingerActive = fingerPainting = fingerPaletteScroll = fingerGridPanning = middlePanning = false;
            objectGesture = false;
        } else nextAutosave = SDL_GetTicks() + 15000;
    });
    auto pauseAction = [&](int action) {
        pauseSel = action;

        if (action < 0 || action >= 4) return;
        UiClickRelease::request();
        const auto& command = menuScript.control(pauseIds[action]).action;
        if (command == "resume") paused = false;
        else if (command == "save_resume") { if (saveEditor(false)) paused = false; }
        else if (command == "save_exit") saveEditor(true);
        else if (command == "save_play") {
            if (saveEditor(true)) { if (playRequested) *playRequested = true; }
        }
        else if (command == "exit" && (snapshot() == savedSnapshot || saveEditor(false, true))) running = false;
    };
    auto openLevelConfig = [&]() {
        editorFingerActive = fingerPainting = fingerPaletteScroll = fingerGridPanning = middlePanning = false;
        RunLevelConfigMenu(win, ren, editorConfig);
    };
    InputSystem editorInput;
    editorInput.scanConnected();

    nlohmann::json texJson;
    {
        const std::string text = ReadTextFile("assets/textures.json");
        if (!text.empty()) {
            try {
                texJson = nlohmann::json::parse(text);
            } catch (...) {
                texJson = nlohmann::json();
            }
        }
    }
    auto texPath = [&](const std::string& section, const std::string& key, const std::string& fallback) -> std::string {
        if (texJson.contains(section) && texJson[section].is_object()) {
            const auto& sectionJson = texJson[section];
            if (sectionJson.contains(key) && sectionJson[key].is_string()) {
                return sectionJson[key].get<std::string>();
            }
        }
        return fallback;
    };

    SDL_Texture* blocksTex = loadTextureWithColorKey(
        ren,
        texPath("textures", "blocks", "assets/Sheets/DF_Blocks-uhd.png"),
        0x9f, 0x61, 0xff);
    if (blocksTex) SDL_SetTextureScaleMode(blocksTex, SDL_SCALEMODE_NEAREST);
    auto blocksFrameList = loadPlistFrameList(texPath("plists", "blocks", "assets/Sheets/DF_Blocks-uhd.plist"));
    GeneratedTerrain generatedTerrain;
    generatedTerrain.regenerate(ren,initialPath);
    std::unordered_map<std::string, Frame> blocksFrameByName;
    blocksFrameByName.reserve(blocksFrameList.size());
    for (const auto& e : blocksFrameList) blocksFrameByName[e.name] = e.frame;
    std::vector<const Frame*> blocksFrameById(65536, nullptr);
    for (const auto& e : blocksFrameList) {
        const int id = parseTileIdFromFrameName(e.name, true);
        if (id < 0 || id >= (int)blocksFrameById.size()) continue;
        blocksFrameById[id] = &e.frame;
    }
    // Fallback: allow names like "3.1" to map to tile 3 if exact numeric frame is missing.
    for (const auto& e : blocksFrameList) {
        const int id = parseTileIdFromFrameName(e.name, false);
        if (id >= 0 && id < (int)blocksFrameById.size() && !blocksFrameById[id]) blocksFrameById[id] = &e.frame;
    }

    auto editorThemeWorld = [&]() {
        return editorConfig.themeOverride > 0 ? editorConfig.themeOverride : editorConfig.world;
    };
    auto editorTileFrame = [&](unsigned short id, int x, int y) -> const Frame* {
        if (const char* key = DefaultTiles::worldOverrideKey(editorThemeWorld(), id, x, y)) {
            auto it = blocksFrameByName.find(key);
            if (it == blocksFrameByName.end()) it = blocksFrameByName.find(std::string(key) + ".png");
            if (it != blocksFrameByName.end()) return &it->second;
        }
        return blocksFrameById[id];
    };
    auto tileColor = [](unsigned short id, Uint8& r, Uint8& g, Uint8& b) {
        if (id == TileIds::BossBarrier) { r = 175; g = 70; b = 225; return; }
        if (id == 1) { r = 120; g = 120; b = 130; return; }
        if (id == 2) { r = 24; g = 26; b = 34; return; }
        if (id == 24) { r = 220; g = 180; b = 40; return; }
        if (id == 28) { r = 80; g = 200; b = 90; return; }
        if (id == 30) { r = 240; g = 80; b = 120; return; }
        if (id == 68) { r = 150; g = 100; b = 255; return; }
        r = 180; g = 180; b = 180;
    };
    SDL_Texture* editorEntities = loadTextureSafe(ren, "assets/Sheets/DF_Enitys-uhd.png");
    const auto editorEntityFrames = loadPlistFrames("assets/Sheets/DF_Enitys-uhd.plist");
    auto drawObjectTexture = [&](int id, const SDL_Rect& rect, bool ghost) {
        const char* key = id == 31 ? "Spring" : (id == 46 ? "Bumper" :
            (id == ObjectIds::MovingPlatform ? "moving_block" : (id == ObjectIds::Shield ? "Shied_icon" :
            (id == ObjectIds::ShellChraker ? "ShellChraker_base" : ""))));
        const auto frame = editorEntityFrames.find(key);
        if (!editorEntities || frame == editorEntityFrames.end()) return false;
        SDL_SetTextureColorMod(editorEntities, ghost ? 80 : 255, ghost ? 80 : 255, ghost ? 80 : 255);
        renderFrame(ren, editorEntities, frame->second, rect);
        SDL_SetTextureColorMod(editorEntities, 255, 255, 255);
        return true;
    };
    auto isAutoTileId = [](unsigned short id) -> bool {
        return DefaultTiles::contains(id);
    };
    auto autoTileForCell = [&](int cx, int cy) -> unsigned short {
        auto occupied = [&](int x, int y) -> bool {
            // Treat outside-map space as connected so auto-tiles extend through borders.
            if (x < 0 || y < 0 || x >= gridW || y >= gridH) return true;
            return isAutoTileId(grid[y * gridW + x]);
        };
        return DefaultTiles::selectAt(cx, cy, occupied);
    };
    auto refreshAutoTileAround = [&](int cx, int cy) {
        for (int y = cy - 1; y <= cy + 1; ++y) {
            for (int x = cx - 2; x <= cx + 2; ++x) {
                if (x < 0 || y < 0 || x >= gridW || y >= gridH) continue;
                const int idx = y * gridW + x;
                if (!isAutoTileId(grid[idx])) continue;
                grid[idx] = autoTileForCell(x, y);
            }
        }
    };
    auto paintAt = [&](int cx, int cy, bool erase) {
        if (cx < 0 || cy < 0 || cx >= gridW || cy >= gridH) return;
        const int idx = cy * gridW + cx;
        const unsigned short chosen = palette[selectedPalette];
        const bool paintAutoTile = isAutoTileId(chosen);
        if (erase) {
            grid[idx] = 2;
            refreshAutoTileAround(cx, cy);
            return;
        }
        if (paintAutoTile) {
            // Seed with a center tile then resolve neighborhood variants.
            grid[idx] = 7;
            refreshAutoTileAround(cx, cy);
            return;
        }
        grid[idx] = chosen;
        // Keep neighboring auto-tiles valid on every tile placement.
        refreshAutoTileAround(cx, cy);
    };
    auto configureSelection = [&](const EditorObjects::Selection& indices) {
        if (indices.empty()) { status("SELECT AN OBJECT ON THIS LAYER"); return; }
        ObjectInstance draft = placedObjects[indices.front()];
        auto inputNumber = [&](int initial, int minimum, int maximum, const std::string& title, int& result) {
            const auto text = RunLocalLevelRenamePrompt(win, ren, std::to_string(initial), title,
                "VALUE (" + std::to_string(minimum) + "-" + std::to_string(maximum) + "): ");
            if (text.empty()) return false;
            try {
                size_t end = 0;
                const int value = std::stoi(text, &end);
                if (end != text.size() || value < minimum || value > maximum) throw std::out_of_range("value");
                result = value;
                return true;
            } catch (...) { statusText = "INVALID VALUE - OBJECT UNCHANGED"; statusUntil = SDL_GetTicks() + 2500; return false; }
        };
        editorFingerActive = fingerPainting = false;
        const bool sameType = std::all_of(indices.begin(), indices.end(), [&](int i) {
            return placedObjects[i].id == draft.id;
        });
        std::optional<int> parameter;
        if (sameType) {
            if (const auto* definition = LevelParameters::definition(draft)) {
                int value = draft.parameterValue.value_or(definition->initial);
                if (!inputNumber(value, definition->minimum, definition->maximum, definition->label, value)) return;
                parameter = value;
            } else if (draft.id == std::to_string(ObjectIds::DiagonalCameraExclusion)) {
                int rotation = std::clamp(draft.parameterValue.value_or(0), 0, 3);
                if (!inputNumber(rotation, 0, 3, "DIAGONAL ROTATION (0-3)", rotation)) return;
                parameter = rotation;
            }
        }
        int layer = draft.layer;
        if (!inputNumber(layer, 0, EditorObjects::maxLayer, "OBJECT LAYER", layer)) return;
        if (!EditorObjects::transform(placedObjects, indices, 0, 0, gridW, gridH,
                layer == draft.layer ? std::optional<int>{} : std::optional<int>{layer}, parameter)) {
            status("EDIT BLOCKED: BOUNDS OR OCCUPIED LAYER");
            return;
        }
        activeLayer = layer;
        status("OBJECT EDIT APPLIED");
    };
    auto configureObjectAt = [&](int cx, int cy) {
        const int index = EditorObjects::find(placedObjects, cx, cy, activeLayer);
        if (index < 0) { status("SELECT AN OBJECT ON THIS LAYER"); return; }
        configureSelection(EditorObjects::Selection{index});
    };
    auto placeObjectAt = [&](int cx, int cy, bool erase) {
        if (cx < 0 || cy < 0 || cx >= gridW || cy >= gridH) return;
        if (erase) { EditorObjects::erase(placedObjects, cx, cy, activeLayer, touchEraseMode); return; }
        if (configureObjects) { configureObjectAt(cx, cy); return; }
        if (selectedObjectPalette < 0 || selectedObjectPalette >= (int)objectPalette.size()) return;
        ObjectInstance obj;
        if (objectPalette[selectedObjectPalette] == ObjectIds::BossCameraOverride &&
            !LevelAllowsInDevelopmentFeatures(editorConfig)) {
            status("ENABLE IN-DEVELOPMENT FEATURES IN LEVEL CONFIG");
            return;
        }
        obj.id = std::to_string(objectPalette[selectedObjectPalette]);
        obj.x = (float)(cx * kEditorTileSize + kEditorTileSize / 2);
        obj.y = (float)(cy * kEditorTileSize + kEditorTileSize / 2);
        obj.layer = activeLayer;
        const int existing = EditorObjects::find(placedObjects, cx, cy, activeLayer);
        if (existing >= 0 && placedObjects[existing].id == obj.id) return;
        if (const auto* parameter = LevelParameters::definition(obj)) obj.parameterValue = parameter->initial;
        if (obj.id == std::to_string(ObjectIds::DiagonalCameraExclusion)) obj.parameterValue = 0;
        EditorObjects::replace(placedObjects, obj);
    };
    auto applyAt = [&](int cx, int cy, bool erase) {
        if (objectTool != ObjectTool::Paint) return;
        if (configureObjects) { configureObjectAt(cx, cy); return; }
        for (const auto& cell : EditorBrush::cells(gridW, gridH, cx, cy, brushSize)) {
            if (objectMode) placeObjectAt(cell.first, cell.second, erase);
            else paintAt(cell.first, cell.second, erase);
        }
    };

    while (running) {
        canvas.prepare();
        int winW = 0, winH = 0;
        getWindowSizeInPixelsCompat(win, winW, winH);
        const auto touchPauseButton = TouchPauseButton::layout(win, winW, winH, true);
        const int margin = std::clamp(std::min(winW, winH) / 80, 6, 12)+UiScale::safePadding(winW,winH,UiScale::preferences.edge);
        const int panelPad=UiScale::safePadding(winW,winH,UiScale::preferences.menu);
        const float toolbarScale=UiScale::fitScale(winW,winH,UiScale::multiplier(UiScale::preferences.percent),420+2*panelPad,550+2*panelPad,margin);
        auto u=[&](int size){return std::max(1,int(std::lround(size*toolbarScale)));};
        ScopedTextScale editorText(toolbarScale);
        // Keep the canvas useful on phone-sized windows while allowing larger,
        // finger-friendly controls when more room is available.
        const int sideW = std::min(std::max(1,(winW-2*margin-2*panelPad)/2),std::clamp(winW / 3,188,280));
        const int gridX = margin;
        const int gridY = margin;
        const int panelX = std::max(gridX + 16, winW - margin - panelPad - sideW);
        const int gridViewW = std::max(120, panelX - gridX - margin);
        const int gridViewH = std::max(120, winH - margin * 2);
        const int baseCell = std::max(12, std::min(gridViewW / std::max(1, gridW), gridViewH / std::max(1, gridH)));
        int cell = std::max(8, (baseCell * editorZoomPercent) / 100);
        const int gridPxW = gridW * cell;
        const int gridPxH = gridH * cell;
        const int maxViewX = std::max(0, gridPxW - gridViewW);
        const int maxViewY = std::max(0, gridPxH - gridViewH);
        viewX = std::clamp(viewX, 0, maxViewX);
        viewY = std::clamp(viewY, 0, maxViewY);
        auto setEditorZoom = [&](int nextZoomPercent, int anchorX, int anchorY) {
            nextZoomPercent = std::clamp(nextZoomPercent, 50, 300);
            if (nextZoomPercent == editorZoomPercent) return;
            const float worldX = ((float)(anchorX - gridX) + (float)viewX) / (float)std::max(1, cell);
            const float worldY = ((float)(anchorY - gridY) + (float)viewY) / (float)std::max(1, cell);
            editorZoomPercent = nextZoomPercent;
            const int nextCell = std::max(8, (baseCell * editorZoomPercent) / 100);
            const int nextMaxViewX = std::max(0, gridW * nextCell - gridViewW);
            const int nextMaxViewY = std::max(0, gridH * nextCell - gridViewH);
            viewX = std::clamp((int)std::lround(worldX * (float)nextCell - (float)(anchorX - gridX)), 0, nextMaxViewX);
            viewY = std::clamp((int)std::lround(worldY * (float)nextCell - (float)(anchorY - gridY)), 0, nextMaxViewY);
        };
        SDL_Rect gridViewport{gridX, gridY, gridViewW, gridViewH};
        const int controlGap = u(8);
        const int controlW = (sideW - controlGap) / 2;
        const int controlH = u(44);
        SDL_Rect tileModeBtn{panelX, margin, controlW, controlH};
        SDL_Rect objectModeBtn{panelX + controlW + controlGap, margin, controlW, controlH};
        SDL_Rect panModeBtn{panelX, margin + controlH + controlGap, controlW, controlH};
        SDL_Rect eraseModeBtn{panelX + controlW + controlGap, margin + controlH + controlGap, controlW, controlH};
        SDL_Rect zoomOutBtn{panelX, margin + (controlH + controlGap) * 2, controlW, controlH};
        SDL_Rect zoomInBtn{panelX + controlW + controlGap, margin + (controlH + controlGap) * 2, controlW, controlH};
        SDL_Rect layerDownBtn{panelX, margin + (controlH + controlGap) * 3, controlW, controlH};
        SDL_Rect layerUpBtn{panelX + controlW + controlGap, layerDownBtn.y, controlW, controlH};
        SDL_Rect brushDownBtn{panelX, margin + (controlH + controlGap) * 4, controlW, controlH};
        SDL_Rect brushUpBtn{panelX + controlW + controlGap, brushDownBtn.y, controlW, controlH};
        SDL_Rect selectBtn{panelX, margin + (controlH + controlGap) * 5, controlW, controlH};
        SDL_Rect moveBtn{panelX + controlW + controlGap, selectBtn.y, controlW, controlH};
        const int paletteStartY = margin + (controlH + controlGap) * 6 + 4;
        const int actionY = winH - margin - panelPad - u(48);
        SDL_Rect configBtn{panelX, actionY, sideW, u(44)};
        SDL_Rect objectConfigBtn{panelX, actionY - u(52), sideW, u(44)};
        const int paletteRowH = u(48);
        const int paletteBottomY = objectConfigBtn.y - u(66);
        const int paletteViewRows = std::max(1, (paletteBottomY - paletteStartY) / paletteRowH);
        const int paletteCountNow = objectMode ? (int)objectPalette.size() : (int)palette.size();
        int& activePaletteScroll = objectMode ? objectPaletteScroll : tilePaletteScroll;
        const int maxPaletteScroll = std::max(0, paletteCountNow - paletteViewRows);
        activePaletteScroll = std::clamp(activePaletteScroll, 0, maxPaletteScroll);
        SDL_Rect paletteViewport{panelX, paletteStartY, sideW, paletteViewRows * paletteRowH};
        const auto fixedPause=UiScale::fixedWindow(winW,winH,380,310,1.f,toolbarScale,margin,panelPad);
        const auto pauseU=[&](int size){return std::max(1,int(std::lround(size*fixedPause.contentScale)));};
        const int pauseW=fixedPause.content.w;
        const int pauseH=fixedPause.content.h;
        SDL_Rect pausePanel{(winW - pauseW) / 2, (winH - pauseH) / 2, pauseW, pauseH};
        const int pauseButtonW = std::max(1,pauseW - pauseU(32));
        const int pauseButtonH = std::max(1,std::min(pauseU(44),(pauseH-pauseU(116))/4));
        SDL_Rect pauseBtns[4];
        for (int i = 0; i < 4; ++i) pauseBtns[i] = {pausePanel.x + pauseU(16),pausePanel.y+pauseU(76)+i*(pauseButtonH+pauseU(8)), pauseButtonW, pauseButtonH};

        SDL_Event e;
        while (running && IosAppSleep::pollEvent(&e)) {
            if(e.type==SDL_EVENT_RENDER_TARGETS_RESET || e.type==SDL_EVENT_RENDER_DEVICE_RESET) {
                generatedTerrain.reset();generatedTerrain.regenerate(ren,initialPath);
                editorPauseBlur.reset();editorTouchBlur.reset();editorControlBlur.reset();
                if (editorPauseScene) SDL_DestroyTexture(editorPauseScene);
                editorPauseScene = nullptr;
            }
            editorInput.handleEvent(e);
            if (e.type == SDL_QUIT) { running = false; break; }
            if (SDL_GetTicks() < inputBlockUntilTicks) continue;
            if (showTouchPauseButton && !paused && TouchPauseButton::pressed(e, win, touchPauseButton, winW, winH)) {
                objectGesture = false;
                editorFingerActive = fingerPainting = false;
                paused = true;
                pauseSel = 0;
                UiClickRelease::request();
                continue;
            }
            canvas.mouseEvent(e);
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || paused) objectGesture = false;
            if (!paused) {
                SDL_Point toolPoint{};
                const bool mouseTool = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID;
                const bool touchTool = e.type == SDL_EVENT_FINGER_DOWN;
                if (mouseTool) toolPoint = {(int)e.button.x, (int)e.button.y};
                if (touchTool) toolPoint = {(int)(e.tfinger.x * winW), (int)(e.tfinger.y * winH)};
                const bool selectTool = ((mouseTool || touchTool) && SDL_PointInRect(&toolPoint, &selectBtn)) ||
                    (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F4);
                const bool moveTool = ((mouseTool || touchTool) && SDL_PointInRect(&toolPoint, &moveBtn)) ||
                    (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F5);
                if (selectTool || moveTool) {
                    setObjectTool(selectTool ? ObjectTool::Select : ObjectTool::Move);
                    continue;
                }
                // Handle a selection gesture before normal brush/pan events.
                if (objectTool != ObjectTool::Paint) {
                    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (SDL_GetModState() & SDL_KMOD_CTRL)) {
                        if (e.key.key == SDLK_a) {
                            objectGesture = false;
                            EditorObjects::selectRect(placedObjects, selection, 0, 0, gridW - 1, gridH - 1, activeLayer, false);
                            continue;
                        }
                        if (e.key.key == SDLK_d) { selection.clear(); objectGesture = false; continue; }
                    }
                    auto gridPoint = [&](SDL_Point pt) {
                        return SDL_Point{
                            (pt.x - gridX + viewX) / cell,
                            (pt.y - gridY + viewY) / cell};
                    };
                    if (!objectGesture && (mouseTool || touchTool) && SDL_PointInRect(&toolPoint, &gridViewport)) {
                        gestureStart = gestureEnd = gridPoint(toolPoint);
                        if (gestureStart.x < 0 || gestureStart.y < 0 || gestureStart.x >= gridW || gestureStart.y >= gridH) continue;
                        const int index = EditorObjects::find(placedObjects, gestureStart.x, gestureStart.y, activeLayer);
                        if (objectTool == ObjectTool::Move && !EditorObjects::selected(selection, index)) {
                            selection.clear();
                            if (index >= 0) selection.push_back(index);
                        }
                        if (objectTool == ObjectTool::Move && selection.empty()) continue;
                        objectGesture = true; objectGestureTouch = touchTool;
                        if (touchTool) objectGestureFinger = e.tfinger.fingerID;
                        editorFingerActive = fingerPainting = false;
                        continue;
                    }
                    if (objectGesture) {
                        const bool fingerEvent = e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_UP ||
                            e.type == SDL_EVENT_FINGER_CANCELED;
                        const bool matchingFinger = objectGestureTouch && fingerEvent && e.tfinger.fingerID == objectGestureFinger;
                        const bool matchingMouseMotion = !objectGestureTouch && e.type == SDL_EVENT_MOUSE_MOTION && e.motion.which != SDL_TOUCH_MOUSEID;
                        const bool matchingMouseUp = !objectGestureTouch && e.type == SDL_EVENT_MOUSE_BUTTON_UP &&
                            e.button.which != SDL_TOUCH_MOUSEID && e.button.button == SDL_BUTTON_LEFT;
                        if (matchingFinger || matchingMouseMotion || matchingMouseUp) {
                            if (e.type == SDL_EVENT_FINGER_CANCELED) { objectGesture = false; continue; }
                            SDL_Point pt = matchingFinger ? SDL_Point{int(e.tfinger.x * winW), int(e.tfinger.y * winH)}
                                : matchingMouseMotion ? SDL_Point{int(e.motion.x), int(e.motion.y)}
                                : SDL_Point{int(e.button.x), int(e.button.y)};
                            gestureEnd = gridPoint(pt);
                            if (objectTool == ObjectTool::Select) {
                                gestureEnd.x = std::clamp(gestureEnd.x, 0, gridW - 1);
                                gestureEnd.y = std::clamp(gestureEnd.y, 0, gridH - 1);
                            }
                            if (matchingMouseUp || e.type == SDL_EVENT_FINGER_UP) {
                                objectGesture = false;
                                if (objectTool == ObjectTool::Move) {
                                    if (SDL_PointInRect(&pt, &gridViewport))
                                        moveSelection(gestureEnd.x - gestureStart.x, gestureEnd.y - gestureStart.y);
                                } else if (gestureStart.x == gestureEnd.x && gestureStart.y == gestureEnd.y) {
                                    const int index = EditorObjects::find(placedObjects, gestureEnd.x, gestureEnd.y, activeLayer);
                                    if (index < 0) selection.clear();
                                    else EditorObjects::toggle(selection, index);
                                } else {
                                    EditorObjects::selectRect(placedObjects, selection, gestureStart.x, gestureStart.y,
                                        gestureEnd.x, gestureEnd.y, activeLayer, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
                                }
                            }
                            continue;
                        }
                        if (mouseTool || touchTool || e.type == SDL_EVENT_MOUSE_WHEEL) continue;
                    }
                    if (objectTool == ObjectTool::Move && !selection.empty()) {
                        int dx = 0, dy = 0;
                        if (e.type == SDL_EVENT_KEY_DOWN) {
                            dx = int(e.key.key == SDLK_RIGHT) - int(e.key.key == SDLK_LEFT);
                            dy = int(e.key.key == SDLK_DOWN) - int(e.key.key == SDLK_UP);
                        } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                            dx = int(e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) - int(e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT);
                            dy = int(e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) - int(e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP);
                        }
                        if (dx || dy) { objectGesture = false; moveSelection(dx, dy); continue; }
                    }
                }
                if ((mouseTool || touchTool) && (SDL_PointInRect(&toolPoint, &layerDownBtn) || SDL_PointInRect(&toolPoint, &layerUpBtn))) {
                    selection.clear(); objectGesture = false;
                    activeLayer = std::clamp(activeLayer + (SDL_PointInRect(&toolPoint, &layerUpBtn) ? 1 : -1), 0, EditorObjects::maxLayer);
                    editorFingerActive = fingerPainting = false;
                    continue;
                }
                if ((mouseTool || touchTool) && (SDL_PointInRect(&toolPoint, &brushDownBtn) || SDL_PointInRect(&toolPoint, &brushUpBtn))) {
                    brushSize = std::clamp(brushSize + (SDL_PointInRect(&toolPoint, &brushUpBtn) ? 1 : -1), 1, EditorBrush::maxSize);
                    editorFingerActive = fingerPainting = false; continue;
                }
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.key == SDLK_COMMA || e.key.key == SDLK_PERIOD)) {
                    brushSize = std::clamp(brushSize + (e.key.key == SDLK_PERIOD ? 1 : -1), 1, EditorBrush::maxSize); continue;
                }
                const bool configObject = ((mouseTool || touchTool) && SDL_PointInRect(&toolPoint, &objectConfigBtn)) ||
                    (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F3);
                if (configObject) {
                    objectGesture = false;
                    if (!selection.empty()) { configureSelection(selection); continue; }
                    resetObjectTool();
                    configureObjects = !configureObjects; objectMode = true;
                    touchPanMode = touchEraseMode = false; editorFingerActive = fingerPainting = false;
                    continue;
                }
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_DELETE) { toggleTouchEraseMode(); continue; }
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && (e.key.key == SDLK_LEFTBRACKET || e.key.key == SDLK_RIGHTBRACKET)) {
                    selection.clear(); objectGesture = false;
                    activeLayer = std::clamp(activeLayer + (e.key.key == SDLK_RIGHTBRACKET ? 1 : -1), 0, EditorObjects::maxLayer); continue;
                }
                bool configure = e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F2;
                configure = configure || (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_WEST);
                SDL_Point point{};
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID) {
                    point = {(int)e.button.x, (int)e.button.y};
                    configure = configure || SDL_PointInRect(&point, &configBtn);
                }
                if (e.type == SDL_EVENT_FINGER_DOWN) {
                    point = {(int)(e.tfinger.x * winW), (int)(e.tfinger.y * winH)};
                    configure = configure || SDL_PointInRect(&point, &configBtn);
                }
                if (configure) { objectGesture = false; openLevelConfig(); continue; }
            }
            if (e.type == SDL_MOUSEWHEEL && !paused) {
                float mx = 0.0f, my = 0.0f;
                SDL_GetMouseState(&mx, &my);
                canvas.mousePoint(mx, my);
                SDL_Point pt{(int)std::lround(mx), (int)std::lround(my)};
                if (SDL_PointInRect(&pt, &paletteViewport)) {
                    const int wheelY = (int)std::lround(e.wheel.y);
                    activePaletteScroll = std::clamp(activePaletteScroll - wheelY, 0, maxPaletteScroll);
                    continue;
                }
                const bool ctrlHeld = (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
                if (ctrlHeld && SDL_PointInRect(&pt, &gridViewport)) {
                    const int wheelY = (int)std::lround(e.wheel.y);
                    if (wheelY != 0) setEditorZoom(editorZoomPercent + wheelY * 25, pt.x, pt.y);
                    continue;
                }
                const bool shiftHeld = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
                const int step = std::max(8, cell * 2);
                if (shiftHeld || e.wheel.x != 0) {
                    viewX -= e.wheel.x * step;
                    if (shiftHeld) viewX -= e.wheel.y * step;
                } else {
                    viewY -= e.wheel.y * step;
                }
                viewX = std::clamp(viewX, 0, maxViewX);
                viewY = std::clamp(viewY, 0, maxViewY);
                continue;
            }
            if (e.type == SDL_FINGERDOWN && !editorFingerActive) {
                activeEditorFinger = e.tfinger.fingerID;
                editorFingerActive = true;
                const int tx = (int)std::lround(e.tfinger.x * winW);
                const int ty = (int)std::lround(e.tfinger.y * winH);
                SDL_Point pt{tx, ty};

                if (paused) {
                    for (int i = 0; i < 4; ++i) if (SDL_PointInRect(&pt, &pauseBtns[i])) pauseAction(i);
                    continue;
                }

                if (SDL_PointInRect(&pt, &tileModeBtn)) {
                    resetObjectTool(); configureObjects = false;
                    objectMode = false;
                    touchPanMode = false;
                    fingerPainting = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &objectModeBtn)) {
                    resetObjectTool(); configureObjects = false;
                    objectMode = true;
                    touchPanMode = false;
                    fingerPainting = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &panModeBtn)) {
                    toggleTouchPanMode();
                    fingerPainting = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &eraseModeBtn)) {
                    toggleTouchEraseMode();
                    fingerPainting = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &zoomOutBtn)) {
                    setEditorZoom(editorZoomPercent - 25, gridX + gridViewW / 2, gridY + gridViewH / 2);
                    fingerPainting = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &zoomInBtn)) {
                    setEditorZoom(editorZoomPercent + 25, gridX + gridViewW / 2, gridY + gridViewH / 2);
                    fingerPainting = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &paletteViewport)) {
                    fingerPainting = false;
                    fingerPaletteScroll = true;
                    fingerPaletteMoved = false;
                    fingerPaletteLastY = ty;
                    fingerPaletteScrollAccum = 0.0f;
                    continue;
                }
                const int paletteCount = objectMode ? (int)objectPalette.size() : (int)palette.size();
                int& paletteScroll = objectMode ? objectPaletteScroll : tilePaletteScroll;
                const int maxScroll = std::max(0, paletteCount - paletteViewRows);
                paletteScroll = std::clamp(paletteScroll, 0, maxScroll);
                for (int row = 0; row < paletteViewRows; ++row) {
                    const int i = paletteScroll + row;
                    if (i >= paletteCount) break;
                    SDL_Rect r{panelX, paletteStartY + row * paletteRowH, sideW - 12, paletteRowH - u(6)};
                    if (SDL_PointInRect(&pt, &r)) {
                        if (objectMode) selectedObjectPalette = i;
                        else selectedPalette = i;
                        fingerPainting = false;
                        break;
                    }
                }
                if (SDL_PointInRect(&pt, &gridViewport)) {
                    if (touchPanMode) {
                        fingerGridPanning = true;
                        fingerGridLastX = e.tfinger.x * winW;
                        fingerGridLastY = e.tfinger.y * winH;
                        fingerGridViewX = (float)viewX;
                        fingerGridViewY = (float)viewY;
                        fingerPainting = false;
                        continue;
                    }
                    const int cx = ((tx - gridX) + viewX) / cell;
                    const int cy = ((ty - gridY) + viewY) / cell;
                    applyAt(cx, cy, touchEraseMode);
                    fingerPainting = !configureObjects;
                } else {
                    fingerPainting = false;
                }
                continue;
            }
            if (e.type == SDL_FINGERMOTION && editorFingerActive && e.tfinger.fingerID == activeEditorFinger) {
                const int tx = (int)std::lround(e.tfinger.x * winW);
                const int ty = (int)std::lround(e.tfinger.y * winH);
                SDL_Point pt{tx, ty};
                if (fingerGridPanning) {
                    const float touchX = e.tfinger.x * winW;
                    const float touchY = e.tfinger.y * winH;
                    fingerGridViewX -= touchX - fingerGridLastX;
                    fingerGridViewY -= touchY - fingerGridLastY;
                    fingerGridViewX = std::clamp(fingerGridViewX, 0.0f, (float)maxViewX);
                    fingerGridViewY = std::clamp(fingerGridViewY, 0.0f, (float)maxViewY);
                    viewX = (int)std::lround(fingerGridViewX);
                    viewY = (int)std::lround(fingerGridViewY);
                    fingerGridLastX = touchX;
                    fingerGridLastY = touchY;
                    continue;
                }
                if (fingerPaletteScroll) {
                    const int dy = fingerPaletteLastY - ty;
                    fingerPaletteLastY = ty;
                    if (std::abs(dy) >= 2) fingerPaletteMoved = true;
                    fingerPaletteScrollAccum += (float)dy / (float)paletteRowH;
                    int steps = (int)std::trunc(fingerPaletteScrollAccum);
                    if (steps != 0) {
                        const int paletteCount = objectMode ? (int)objectPalette.size() : (int)palette.size();
                        int& paletteScroll = objectMode ? objectPaletteScroll : tilePaletteScroll;
                        const int maxScroll = std::max(0, paletteCount - paletteViewRows);
                        paletteScroll = std::clamp(paletteScroll + steps, 0, maxScroll);
                        fingerPaletteScrollAccum -= (float)steps;
                    }
                    continue;
                }
                if (paused || !fingerPainting) continue;
                if (SDL_PointInRect(&pt, &gridViewport)) {
                    const int cx = ((tx - gridX) + viewX) / cell;
                    const int cy = ((ty - gridY) + viewY) / cell;
                    applyAt(cx, cy, touchEraseMode);
                }
                continue;
            }
            if ((e.type == SDL_FINGERUP || e.type == SDL_EVENT_FINGER_CANCELED) &&
                editorFingerActive && e.tfinger.fingerID == activeEditorFinger) {
                if (e.type == SDL_FINGERUP && fingerPaletteScroll) {
                    const int tx = (int)std::lround(e.tfinger.x * winW);
                    const int ty = (int)std::lround(e.tfinger.y * winH);
                    SDL_Point pt{tx, ty};
                    if (!fingerPaletteMoved && SDL_PointInRect(&pt, &paletteViewport)) {
                        const int paletteCount = objectMode ? (int)objectPalette.size() : (int)palette.size();
                        int& paletteScroll = objectMode ? objectPaletteScroll : tilePaletteScroll;
                        const int maxScroll = std::max(0, paletteCount - paletteViewRows);
                        paletteScroll = std::clamp(paletteScroll, 0, maxScroll);
                        for (int row = 0; row < paletteViewRows; ++row) {
                            const int i = paletteScroll + row;
                            if (i >= paletteCount) break;
                            SDL_Rect r{panelX, paletteStartY + row * paletteRowH, sideW - 12, paletteRowH - u(6)};
                            if (SDL_PointInRect(&pt, &r)) {
                                if (objectMode) selectedObjectPalette = i;
                                else selectedPalette = i;
                                break;
                            }
                        }
                    }
                }
                fingerPaletteScroll = false;
                fingerPaletteMoved = false;
                fingerPaletteScrollAccum = 0.0f;
                fingerGridPanning = false;
                activeEditorFinger = 0;
                editorFingerActive = false;
                fingerPainting = false;
                continue;
            }
            // Some platforms still emit compatibility mouse events for a touch
            // even when SDL_HINT_TOUCH_MOUSE_EVENTS is disabled.  Do not let the
            // synthesized click toggle PAN or ERASE a second time.
            const bool touchGeneratedMouseEvent =
                ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
                 e.button.which == SDL_TOUCH_MOUSEID) ||
                (e.type == SDL_MOUSEMOTION && e.motion.which == SDL_TOUCH_MOUSEID);
            if (touchGeneratedMouseEvent) continue;
            if (e.type == SDL_KEYDOWN && e.key.repeat == 0) {
                if (e.key.key == SDLK_F11) {
#if !PLATFORMER_MOBILE
                    const Uint32 flags = SDL_GetWindowFlags(win);
                    const bool isFullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
                    SDL_SetWindowFullscreen(win, !isFullscreen);
#endif
                    continue;
                }
                if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) {
                    objectGesture = false;
                    paused = !paused;
                    continue;
                }
                if (paused) {
                    pauseSel=MenuFocus::move(pauseSel,4,MenuFocus::fromEvent(e),[&](int i){return pauseBtns[i];});
                    if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) pauseAction(pauseSel);
                    continue;
                }
                if (e.key.key >= SDLK_1 && e.key.key <= SDLK_9) {
                    int idx = (int)(e.key.key - SDLK_1);
                    if (objectMode) {
                        if (idx >= 0 && idx < (int)objectPalette.size()) selectedObjectPalette = idx;
                    } else {
                        if (idx >= 0 && idx < (int)palette.size()) selectedPalette = idx;
                    }
                }
                if (e.key.key == SDLK_o || e.key.key == SDLK_O) {
                    resetObjectTool(); configureObjects = false;
                    objectMode = !objectMode;
                }
                if (e.key.key == SDLK_MINUS || e.key.key == SDLK_KP_MINUS) {
                    setEditorZoom(editorZoomPercent - 25, gridX + gridViewW / 2, gridY + gridViewH / 2);
                }
                if (e.key.key == SDLK_EQUALS || e.key.key == SDLK_PLUS || e.key.key == SDLK_KP_PLUS) {
                    setEditorZoom(editorZoomPercent + 25, gridX + gridViewW / 2, gridY + gridViewH / 2);
                }
                if ((e.key.key == SDLK_c || e.key.key == SDLK_C) && touchEraseMode) {
                    std::fill(grid.begin(), grid.end(), (unsigned short)2);
                    for (int x = 0; x < gridW; ++x) grid[(gridH - 1) * gridW + x] = 1;
                    const int spawnX = std::min(3, std::max(0, gridW - 1));
                    const int spawnY = std::max(0, gridH - 4);
                    grid[spawnY * gridW + spawnX] = 28;
                    placedObjects.erase(std::remove_if(placedObjects.begin(), placedObjects.end(), [&](const auto& obj) { return obj.layer == activeLayer; }), placedObjects.end());
                }
                if (e.key.key == SDLK_LEFT) viewX = std::max(0, viewX - std::max(8, cell * 2));
                if (e.key.key == SDLK_RIGHT) viewX = std::min(maxViewX, viewX + std::max(8, cell * 2));
                if (e.key.key == SDLK_UP) viewY = std::max(0, viewY - std::max(8, cell * 2));
                if (e.key.key == SDLK_DOWN) viewY = std::min(maxViewY, viewY + std::max(8, cell * 2));
                if (e.key.key == SDLK_s || e.key.key == SDLK_S) saveEditor(false);

            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const bool isBackBtn =
                    e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK ||
                    e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST;
                const bool isAcceptBtn =
                    e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH ||
                    e.gbutton.button == SDL_GAMEPAD_BUTTON_START;
                if (isBackBtn) {
                    objectGesture = false;
                    paused = !paused;
                    continue;
                }
                if (paused) {
                    pauseSel=MenuFocus::move(pauseSel,4,MenuFocus::fromEvent(e),[&](int i){return pauseBtns[i];});
                    if (isAcceptBtn) pauseAction(pauseSel);
                    continue;
                }
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP) {
                    if (objectMode) {
                        selectedObjectPalette = (selectedObjectPalette + (int)objectPalette.size() - 1) % (int)objectPalette.size();
                    } else {
                        selectedPalette = (selectedPalette + (int)palette.size() - 1) % (int)palette.size();
                    }
                    continue;
                }
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
                    if (objectMode) {
                        selectedObjectPalette = (selectedObjectPalette + 1) % (int)objectPalette.size();
                    } else {
                        selectedPalette = (selectedPalette + 1) % (int)palette.size();
                    }
                    continue;
                }
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_NORTH) {
                    resetObjectTool(); configureObjects = false;
                    objectMode = !objectMode;
                    continue;
                }
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && paused) {
                SDL_Point pt{(int)e.button.x, (int)e.button.y};
                for (int i = 0; i < 4; ++i) if (SDL_PointInRect(&pt, &pauseBtns[i])) pauseAction(i);
                continue;
            }
            if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEMOTION) {
                if (paused) continue;
                if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && touchPanMode) {
                    SDL_Point pt{(int)e.button.x, (int)e.button.y};
                    if (SDL_PointInRect(&pt, &gridViewport)) {
                        middlePanning = true;
                        lastPanMouseX = e.button.x;
                        lastPanMouseY = e.button.y;
                        continue;
                    }
                }
                if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_MIDDLE) {
                    SDL_Point pt{(int)e.button.x, (int)e.button.y};
                    if (SDL_PointInRect(&pt, &gridViewport)) {
                        middlePanning = true;
                        lastPanMouseX = e.button.x;
                        lastPanMouseY = e.button.y;
                        continue;
                    }
                }
                if (e.type == SDL_MOUSEMOTION && middlePanning) {
                    const int dx = e.motion.x - lastPanMouseX;
                    const int dy = e.motion.y - lastPanMouseY;
                    lastPanMouseX = e.motion.x;
                    lastPanMouseY = e.motion.y;
                    viewX = std::clamp(viewX - dx, 0, maxViewX);
                    viewY = std::clamp(viewY - dy, 0, maxViewY);
                    continue;
                }
                bool dragPaint = (e.type == SDL_MOUSEMOTION) && ((e.motion.state & SDL_BUTTON_LMASK) || (e.motion.state & SDL_BUTTON_RMASK));
                bool clickPaint = (e.type == SDL_MOUSEBUTTONDOWN) && (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT);
                if (!dragPaint && !clickPaint) continue;
                if (configureObjects && dragPaint) continue;
                int mx = (e.type == SDL_MOUSEMOTION) ? e.motion.x : e.button.x;
                int my = (e.type == SDL_MOUSEMOTION) ? e.motion.y : e.button.y;
                bool erase = false;
                if (e.type == SDL_MOUSEBUTTONDOWN) {
                    erase = (e.button.button == SDL_BUTTON_RIGHT) ||
                            (e.button.button == SDL_BUTTON_LEFT && touchEraseMode);
                }
                if (e.type == SDL_MOUSEMOTION) {
                    erase = ((e.motion.state & SDL_BUTTON_RMASK) != 0) ||
                            (((e.motion.state & SDL_BUTTON_LMASK) != 0) && touchEraseMode);
                }
                SDL_Point pt{mx, my};
                if (SDL_PointInRect(&pt, &gridViewport)) {
                    int cx = ((mx - gridX) + viewX) / cell;
                    int cy = ((my - gridY) + viewY) / cell;
                    applyAt(cx, cy, erase);
                }
            }
            if (e.type == SDL_MOUSEBUTTONUP &&
                (e.button.button == SDL_BUTTON_MIDDLE || e.button.button == SDL_BUTTON_LEFT)) {
                middlePanning = false;
                continue;
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT) {
                if (paused) continue;
                int mx = e.button.x;
                int my = e.button.y;
                SDL_Point pt{mx, my};
                if (SDL_PointInRect(&pt, &tileModeBtn)) {
                    resetObjectTool(); configureObjects = false;
                    objectMode = false;
                    touchPanMode = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &objectModeBtn)) {
                    resetObjectTool(); configureObjects = false;
                    objectMode = true;
                    touchPanMode = false;
                    continue;
                }
                if (SDL_PointInRect(&pt, &panModeBtn)) {
                    toggleTouchPanMode();
                    continue;
                }
                if (SDL_PointInRect(&pt, &eraseModeBtn)) {
                    toggleTouchEraseMode();
                    continue;
                }
                if (SDL_PointInRect(&pt, &zoomOutBtn)) {
                    setEditorZoom(editorZoomPercent - 25, gridX + gridViewW / 2, gridY + gridViewH / 2);
                    continue;
                }
                if (SDL_PointInRect(&pt, &zoomInBtn)) {
                    setEditorZoom(editorZoomPercent + 25, gridX + gridViewW / 2, gridY + gridViewH / 2);
                    continue;
                }
                const int paletteCount = objectMode ? (int)objectPalette.size() : (int)palette.size();
                int& paletteScroll = objectMode ? objectPaletteScroll : tilePaletteScroll;
                const int maxScroll = std::max(0, paletteCount - paletteViewRows);
                paletteScroll = std::clamp(paletteScroll, 0, maxScroll);
                for (int row = 0; row < paletteViewRows; ++row) {
                    const int i = paletteScroll + row;
                    if (i >= paletteCount) break;
                    SDL_Rect r{panelX, paletteStartY + row * paletteRowH, sideW - 12, paletteRowH - u(6)};
                    if (mx >= r.x && my >= r.y && mx < r.x + r.w && my < r.y + r.h) {
                        if (objectMode) selectedObjectPalette = i;
                        else selectedPalette = i;
                    }
                }
            }
        }

        // Render into a temporary texture when the pause panel or touch pause
        // control needs a backdrop. Other editor sessions draw to the window.
        if ((paused || showTouchPauseButton || UnifiedMenu::enabled()) && winW>0 && winH>0) {
            if (!editorPauseScene || pauseSceneW!=winW || pauseSceneH!=winH) {
                if (editorPauseScene) SDL_DestroyTexture(editorPauseScene);
                editorPauseScene=SDL_CreateTexture(ren,SDL_PIXELFORMAT_RGBA8888,SDL_TEXTUREACCESS_TARGET,winW,winH);
                pauseSceneW=winW; pauseSceneH=winH;
            }
        } else {
            if (editorPauseScene) SDL_DestroyTexture(editorPauseScene);
            editorPauseScene=nullptr; editorPauseBlur.reset(); editorTouchBlur.reset();
        }
        const bool pauseSceneActive=(paused || showTouchPauseButton || UnifiedMenu::enabled()) && editorPauseScene && SDL_SetRenderTarget(ren,editorPauseScene);
        if (pauseSceneActive) {
            SDL_SetRenderLogicalPresentation(ren,0,0,SDL_LOGICAL_PRESENTATION_DISABLED);
            SDL_SetRenderScale(ren,1,1);
            SDL_SetRenderViewport(ren,nullptr); SDL_SetRenderClipRect(ren,nullptr);
        }
        SDL_SetRenderDrawColor(ren, 18, 20, 26, 255);
        SDL_RenderClear(ren);
        SDL_SetRenderClipRect(ren, &gridViewport);

        const int drawX0 = std::max(0, viewX / cell);
        const int drawY0 = std::max(0, viewY / cell);
        const int drawX1 = std::min(gridW - 1, (viewX + gridViewW + cell - 1) / cell);
        const int drawY1 = std::min(gridH - 1, (viewY + gridViewH + cell - 1) / cell);
        for (int y = drawY0; y <= drawY1; ++y) {
            for (int x = drawX0; x <= drawX1; ++x) {
                unsigned short id = grid[y * gridW + x];
                SDL_Rect rc{gridX + x * cell - viewX, gridY + y * cell - viewY, cell, cell};
                const auto occupied=[&](int tx,int ty){
                    if(tx<0 || ty<0 || tx>=gridW || ty>=gridH)return true;
                    return DefaultTiles::joins(grid[ty*gridW+tx],tx-x,ty-y);
                };
                const int theme = editorThemeWorld();
                if(theme != 3 && theme != 6 && generatedTerrain.draw(ren,id,x,y,SDL_FRect{(float)rc.x,(float)rc.y,(float)rc.w,(float)rc.h},occupied))continue;
                const Frame* f = editorTileFrame(id, x, y);
                if (blocksTex && f) {
                    renderTileFrame(ren, blocksTex, *f, SDL_FRect{(float)rc.x,(float)rc.y,(float)rc.w,(float)rc.h});
                } else {
                    Uint8 r, g, b;
                    tileColor(id, r, g, b);
                    SDL_SetRenderDrawColor(ren, r, g, b, 255);
                    SDL_RenderFillRect(ren, &rc);
                }
            }
        }
        auto objectColor = [](int id, Uint8& r, Uint8& g, Uint8& b) {
            if (id == 31) { r = 110; g = 230; b = 140; return; }
            if (id == 46) { r = 240; g = 110; b = 120; return; }
            if (id == 57) { r = 120; g = 240; b = 255; return; } // fast travel up
            if (id == 58) { r = 120; g = 220; b = 200; return; } // fast travel down
            if (id == 59) { r = 255; g = 210; b = 120; return; } // fast travel left
            if (id == 60) { r = 255; g = 170; b = 120; return; } // fast travel right
            if (id == 61) { r = 210; g = 150; b = 255; return; } // fast travel exit
            if (id == 62) { r = 100; g = 170; b = 255; return; } // level wrap x
            if (id == 63) { r = 100; g = 205; b = 255; return; } // level wrap y
            if (id == 69) { r = 255; g = 135; b = 80; return; } // disable wrap x
            if (id == 70) { r = 255; g = 95; b = 145; return; } // disable wrap y
            if (id == 64) { r = 255; g = 230; b = 90; return; } // key
            if (id == 65) { r = 150; g = 110; b = 255; return; } // door
            if (id == 67) { r = 120; g = 180; b = 255; return; }
            if (id == ObjectIds::Pickup) { r = 120; g = 255; b = 185; return; } // pickup
            if (id == ObjectIds::Goal) { r = 255; g = 245; b = 150; return; } // goal
            if (id == ObjectIds::ShellChraker) { r = 220; g = 45; b = 35; return; }
            if (id == ObjectIds::MovingPlatform) { r = 130; g = 155; b = 185; return; }
            if (id == ObjectIds::Shield) { r = 90; g = 160; b = 255; return; }
            if (id == ObjectIds::BossCameraOverride) { r = 65; g = 240; b = 255; return; }
            if (id == ObjectIds::CameraExclusion) { r = 255; g = 70; b = 180; return; }
            if (id == ObjectIds::DiagonalCameraExclusion) { r = 255; g = 150; b = 70; return; }
            r = 220; g = 220; b = 240;
        };
        auto objectLabel = [&](int id) -> std::string {
            if (id == 31) return "SPRING (31)";
            if (id == 46) return "BUMPER (46)";
            if (id == 57) return "FAST UP (57)";
            if (id == 58) return "FAST DOWN (58)";
            if (id == 59) return "FAST LEFT (59)";
            if (id == 60) return "FAST RIGHT (60)";
            if (id == 61) return "FAST EXIT (61)";
            if (id == 67) return "END SIGN (67)";
            auto it = objectTypeById.find(id);
            if (it != objectTypeById.end()) return editorObjectLabelFromType(it->second, id);
            return std::string("Obj ") + std::to_string(id);
        };
        auto objectTag = [](int id) -> const char* {
            if (id == ObjectIds::BossCameraOverride) return "BC";
            if (id == ObjectIds::CameraExclusion) return "CAM";
            if (id == ObjectIds::DiagonalCameraExclusion) return "DIA";
            if (id == 57) return "UP";
            if (id == 58) return "DN";
            if (id == 59) return "LT";
            if (id == 60) return "RT";
            if (id == 61) return "EX";
            if (id == 62) return "WX";
            if (id == 63) return "WY";
            if (id == 69) return "NX";
            if (id == 70) return "NY";
            return "";
        };
        auto editorOrder = EditorObjects::renderOrder(placedObjects);
        std::stable_partition(editorOrder.begin(), editorOrder.end(), [&](int index) { return placedObjects[index].layer != activeLayer; });
        for (int objectIndex : editorOrder) {
            const auto& obj = placedObjects[objectIndex];
            int id = 0;
            try { id = std::stoi(obj.id); } catch (...) { id = 0; }
            if (id <= 0) continue;
            const int cx = (int)std::floor(obj.x / (float)kEditorTileSize);
            const int cy = (int)std::floor(obj.y / (float)kEditorTileSize);
            if (cx < 0 || cy < 0 || cx >= gridW || cy >= gridH) continue;
            SDL_Rect rc{gridX + cx * cell - viewX, gridY + cy * cell - viewY, cell, cell};
            if (rc.x + rc.w < gridX || rc.y + rc.h < gridY || rc.x > gridX + gridViewW || rc.y > gridY + gridViewH) continue;
            Uint8 r = 220, g = 220, b = 240;
            objectColor(id, r, g, b);
            if (obj.layer != activeLayer) { r /= 3; g /= 3; b /= 3; }
            SDL_SetRenderDrawColor(ren, r, g, b, 200);
            SDL_Rect in{rc.x + std::max(2, cell / 6), rc.y + std::max(2, cell / 6), std::max(4, cell - std::max(4, cell / 3)), std::max(4, cell - std::max(4, cell / 3))};
            if (id == ObjectIds::DiagonalCameraExclusion) {
                const int rotation = std::clamp(obj.parameterValue.value_or(0), 0, 3);
                for (int row = 0; row < in.h; ++row) {
                    const float t = static_cast<float>(row) / std::max(1, in.h - 1);
                    const float left = (rotation == 0 ? 1 - t : rotation == 3 ? t : 0) * (in.w - 1);
                    const float right = (rotation == 1 ? t : rotation == 2 ? 1 - t : 1) * (in.w - 1);
                    SDL_RenderLine(ren, in.x + left, in.y + row, in.x + right, in.y + row);
                }
            } else if (!drawObjectTexture(id, in, obj.layer != activeLayer)) SDL_RenderFillRect(ren, &in);
            if (EditorObjects::selected(selection, objectIndex)) {
                SDL_SetRenderDrawColor(ren, 65, 255, 220, 255);
                SDL_Rect selectedRect{rc.x + 1, rc.y + 1, std::max(1, rc.w - 2), std::max(1, rc.h - 2)};
                SDL_RenderRect(ren, &selectedRect);
                if (objectGesture && objectTool == ObjectTool::Move) {
                    SDL_Rect target = selectedRect;
                    target.x += (gestureEnd.x - gestureStart.x) * cell;
                    target.y += (gestureEnd.y - gestureStart.y) * cell;
                    SDL_RenderRect(ren, &target);
                }
            }
            const std::string valueTag = (obj.parameterValue ? std::to_string(id) + "=" + std::to_string(*obj.parameterValue) : std::to_string(id)) + " L" + std::to_string(obj.layer);
            DrawGameText(ren, rc.x + 3, rc.y + 3, std::max(1, cell / 24), valueTag);
            const char* tag = objectTag(id);
            if (tag[0] != '\0') {
                const int tagScale = std::max(1, cell / 24);
                const int tx = rc.x + rc.w - 4 - MeasureTextWidth(tagScale, tag);
                const int ty = rc.y + rc.h - 12;
                DrawGameText(ren, tx, ty, tagScale, tag);
            }
        }
        // Draw grid lines after tiles so visual cells align exactly with paint hitboxes.
        SDL_SetRenderDrawColor(ren, 34, 40, 56, 255);
        for (int x = drawX0; x <= drawX1 + 1; ++x) {
            int gx = gridX + x * cell - viewX;
            SDL_RenderLine(ren, (float)gx, (float)gridY, (float)gx, (float)(gridY + gridViewH));
        }
        for (int y = drawY0; y <= drawY1 + 1; ++y) {
            int gy = gridY + y * cell - viewY;
            SDL_RenderLine(ren, (float)gridX, (float)gy, (float)(gridX + gridViewW), (float)gy);
        }
        SDL_SetRenderDrawColor(ren, 90, 110, 140, 255);
        if (!paused && objectTool == ObjectTool::Paint && !configureObjects && !touchPanMode && SDL_GetMouseFocus() == win) {
            float mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
                canvas.mousePoint(mx, my);
            if (mx >= gridX && mx < gridX + gridViewW && my >= gridY && my < gridY + gridViewH) {
                const int cx = ((int)mx - gridX + viewX) / cell, cy = ((int)my - gridY + viewY) / cell;
                SDL_SetRenderDrawColor(ren, touchEraseMode ? 255 : 140, touchEraseMode ? 95 : 220, 130, 255);
                for (const auto& position : EditorBrush::cells(gridW, gridH, cx, cy, brushSize)) {
                    SDL_Rect preview{gridX + position.first * cell - viewX, gridY + position.second * cell - viewY, cell, cell};
                    SDL_RenderRect(ren, &preview);
                }
            }
        }
        if (objectGesture && objectTool == ObjectTool::Select) {
            SDL_Rect marquee{gridX + std::min(gestureStart.x, gestureEnd.x) * cell - viewX,
                gridY + std::min(gestureStart.y, gestureEnd.y) * cell - viewY,
                (std::abs(gestureEnd.x - gestureStart.x) + 1) * cell,
                (std::abs(gestureEnd.y - gestureStart.y) + 1) * cell};
            SDL_SetRenderDrawColor(ren, 65, 255, 220, 255);
            SDL_RenderRect(ren, &marquee);
        }
        SDL_SetRenderClipRect(ren, nullptr);
        SDL_Rect border{gridX - 1, gridY - 1, gridViewW + 2, gridViewH + 2};
        SDL_RenderDrawRect(ren, &border);

        if(UnifiedMenu::enabled()&&pauseSceneActive&&(!editorControlBlur.texture()||SDL_GetTicks()-lastEditorControlBlur>=100)) {
            editorControlBlur.capture(ren,editorPauseScene,ModalBackdrop::Profile::GlassButtons);
            lastEditorControlBlur=SDL_GetTicks();
        }
        UnifiedMenu::ScopedSkin editorSkin(ren,&editorControlBlur);
        skin.draw(ren,SDL_Rect{panelX-6,margin-6,sideW+12,winH-margin*2+12},false,true);
        const int helpScale = 1;
        DrawGameText(ren, panelX + 4, objectConfigBtn.y - 40, helpScale,
            objectTool == ObjectTool::Select ? "TAP / DRAG TO SELECT" :
            objectTool == ObjectTool::Move ? "DRAG OBJECTS / ARROW KEYS" :
            configureObjects ? menuScript.text("configure_hint") : (touchPanMode ? menuScript.text("pan_hint") : (touchEraseMode ? menuScript.text("delete_hint") : menuScript.text("place_hint"))));
        DrawGameText(ren, panelX + 4, objectConfigBtn.y - 24, helpScale,
            objectTool != ObjectTool::Paint ? std::to_string(selection.size()) + " SELECTED" : menuScript.text("keys_hint"));
        if (!statusText.empty() && SDL_GetTicks() < statusUntil)
            DrawGameText(ren, panelX + 4, objectConfigBtn.y - 56, 1, statusText);
        skin.draw(ren, configBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,configBtn,UnifiedMenu::Icon::Settings,menuScript.control("config").label);
        else DrawGameText(ren, configBtn.x + (configBtn.w - MeasureTextWidth(2, menuScript.control("config").label)) / 2, configBtn.y + 12, 2, menuScript.control("config").label);
        skin.draw(ren, objectConfigBtn, configureObjects || !selection.empty());
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,objectConfigBtn,UnifiedMenu::Icon::Settings,menuScript.control("object_config").label);
        else DrawGameText(ren, objectConfigBtn.x + (objectConfigBtn.w - MeasureTextWidth(2, menuScript.control("object_config").label)) / 2, objectConfigBtn.y + 12, 2, menuScript.control("object_config").label);
        skin.draw(ren, brushDownBtn);
        skin.draw(ren, brushUpBtn);
        const std::string brushLabel = "BRUSH " + std::to_string(brushSize) + "x" + std::to_string(brushSize);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,brushDownBtn,UnifiedMenu::Icon::Minus,"-");
        else DrawGameText(ren, brushDownBtn.x + 8, brushDownBtn.y + 14, 2, "-");
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,brushUpBtn,UnifiedMenu::Icon::Plus,"+");
        else DrawGameText(ren, brushUpBtn.x + brushUpBtn.w - 20, brushUpBtn.y + 14, 2, "+");
        DrawGameText(ren, panelX + (sideW - MeasureTextWidth(2, brushLabel)) / 2, brushDownBtn.y + 14, 2, brushLabel);
        skin.draw(ren, selectBtn, objectTool == ObjectTool::Select);
        skin.draw(ren, moveBtn, objectTool == ObjectTool::Move);
        if (UnifiedMenu::enabled()) {
            UnifiedMenu::label(ren, selectBtn, UnifiedMenu::Icon::Grid, "SELECT");
            UnifiedMenu::label(ren, moveBtn, UnifiedMenu::Icon::Move, "MOVE");
        } else {
            DrawGameText(ren, selectBtn.x + 5, selectBtn.y + u(12), 1, "SELECT");
            DrawGameText(ren, moveBtn.x + 5, moveBtn.y + u(12), 1, "MOVE");
        }
        skin.draw(ren, layerDownBtn);
        skin.draw(ren, layerUpBtn);
        const std::string layerLabel = "LAYER " + std::to_string(activeLayer);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,layerDownBtn,UnifiedMenu::Icon::Minus,"-");
        else DrawGameText(ren, layerDownBtn.x + 8, layerDownBtn.y + 14, 2, "-");
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,layerUpBtn,UnifiedMenu::Icon::Plus,"+");
        else DrawGameText(ren, layerUpBtn.x + layerUpBtn.w - 20, layerUpBtn.y + 14, 2, "+");
        DrawGameText(ren, panelX + (sideW - MeasureTextWidth(2, layerLabel)) / 2, layerDownBtn.y + 14, 2, layerLabel);

        SDL_SetRenderDrawColor(ren, objectMode ? 50 : 90, objectMode ? 70 : 110, objectMode ? 90 : 170, 255);
        skin.draw(ren, tileModeBtn, !objectMode);
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &tileModeBtn);
        const char* tileModeLabel = controlW < 105 ? menuScript.text("tile_short").c_str() : menuScript.text("tiles").c_str();
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,tileModeBtn,UnifiedMenu::Icon::Grid,tileModeLabel);
        else DrawGameText(ren, tileModeBtn.x + std::max(4, (tileModeBtn.w - MeasureTextWidth(2, tileModeLabel)) / 2), tileModeBtn.y + 13, 2, tileModeLabel);
        SDL_SetRenderDrawColor(ren, objectMode ? 90 : 50, objectMode ? 110 : 70, objectMode ? 170 : 90, 255);
        skin.draw(ren, objectModeBtn, objectMode);
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &objectModeBtn);
        const char* objectModeLabel = controlW < 120 ? menuScript.text("object_short").c_str() : menuScript.text("objects").c_str();
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,objectModeBtn,UnifiedMenu::Icon::Layers,objectModeLabel);
        else DrawGameText(ren, objectModeBtn.x + std::max(4, (objectModeBtn.w - MeasureTextWidth(2, objectModeLabel)) / 2), objectModeBtn.y + 13, 2, objectModeLabel);

        SDL_SetRenderDrawColor(ren, touchPanMode ? 90 : 50, touchPanMode ? 120 : 70, touchPanMode ? 170 : 90, 255);
        skin.draw(ren, panModeBtn, touchPanMode);
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &panModeBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,panModeBtn,UnifiedMenu::Icon::Move,menuScript.control("pan").label);
        else DrawGameText(ren, panModeBtn.x + std::max(4, (panModeBtn.w - MeasureTextWidth(2, menuScript.control("pan").label)) / 2), panModeBtn.y + 13, 2, menuScript.control("pan").label);
        SDL_SetRenderDrawColor(ren, touchEraseMode ? 150 : 50, touchEraseMode ? 75 : 70, touchEraseMode ? 75 : 90, 255);
        skin.draw(ren, eraseModeBtn, touchEraseMode);
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &eraseModeBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,eraseModeBtn,UnifiedMenu::Icon::Trash,menuScript.control("delete").label);
        else DrawGameText(ren, eraseModeBtn.x + std::max(4, (eraseModeBtn.w - MeasureTextWidth(2, menuScript.control("delete").label)) / 2), eraseModeBtn.y + 13, 2, menuScript.control("delete").label);

        SDL_SetRenderDrawColor(ren, 55, 65, 90, 255);
        skin.draw(ren, zoomOutBtn, false);
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &zoomOutBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,zoomOutBtn,UnifiedMenu::Icon::Minus,"-");
        else DrawGameText(ren, zoomOutBtn.x + std::max(4, (zoomOutBtn.w - MeasureTextWidth(2, "-")) / 2), zoomOutBtn.y + 13, 2, "-");
        SDL_SetRenderDrawColor(ren, 55, 65, 90, 255);
        skin.draw(ren, zoomInBtn, false);
        SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &zoomInBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,zoomInBtn,UnifiedMenu::Icon::Plus,"+");
        else DrawGameText(ren, zoomInBtn.x + std::max(4, (zoomInBtn.w - MeasureTextWidth(2, "+")) / 2), zoomInBtn.y + 13, 2, "+");
        const std::string zoomLabel = std::to_string(editorZoomPercent) + "%";
        DrawGameText(ren, panelX + std::max(4, (sideW - MeasureTextWidth(1, zoomLabel)) / 2), zoomOutBtn.y + zoomOutBtn.h - 13, 1, zoomLabel);

        const int paletteCount = objectMode ? (int)objectPalette.size() : (int)palette.size();
        int& paletteScroll = objectMode ? objectPaletteScroll : tilePaletteScroll;
        const int paletteMaxScroll = std::max(0, paletteCount - paletteViewRows);
        paletteScroll = std::clamp(paletteScroll, 0, paletteMaxScroll);
        for (int row = 0; row < paletteViewRows; ++row) {
            const int i = paletteScroll + row;
            if (i >= paletteCount) break;
            const bool selected = objectMode ? (i == selectedObjectPalette) : (i == selectedPalette);
            SDL_Rect r{panelX, paletteStartY + row * paletteRowH, sideW - 12, paletteRowH - u(6)};
            SDL_SetRenderDrawColor(ren, selected ? 70 : 45, selected ? 100 : 65, selected ? 160 : 95, 255);
            skin.draw(ren, r, selected);
            SDL_SetRenderDrawColor(ren, 220, 220, 230, 255);
            SDL_RenderDrawRect(ren, &r);
            if (!objectMode) {
                const unsigned short pid = palette[i];
                const Frame* pf = editorTileFrame(pid, 0, 0);
                SDL_Rect sw{r.x + 6, r.y + 6, 24, 24};
                if (blocksTex && pf) {
                    renderFrame(ren, blocksTex, *pf, sw);
                } else {
                    Uint8 tr, tg, tb;
                    tileColor(pid, tr, tg, tb);
                    SDL_SetRenderDrawColor(ren, tr, tg, tb, 255);
                    SDL_RenderFillRect(ren, &sw);
                }
                if (pid == 7) {
                    DrawGameText(ren, r.x + 38, r.y + 8, 2, menuScript.text("ground"));
                } else if (pid == TileIds::CyclingBlock || pid == 68) {
                    DrawGameText(ren, r.x + 38, r.y + 8, 1, pid == 68 ? "BOSS START (68)" : "CYCLING BLOCK (48)");
                } else if (pid == TileIds::BossBarrier) {
                    DrawGameText(ren, r.x + 38, r.y + 8, 2, menuScript.text("boss_barrier"));
                } else {
                    DrawGameText(ren, r.x + 38, r.y + 8, 2, std::string("Tile ") + std::to_string((int)pid));
                }
            } else {
                const int oid = objectPalette[i];
                Uint8 tr = 220, tg = 220, tb = 240;
                objectColor(oid, tr, tg, tb);
                SDL_SetRenderDrawColor(ren, tr, tg, tb, 255);
                SDL_Rect sw{r.x + 6, r.y + 6, 24, 24};
                if (!drawObjectTexture(oid, sw, false)) SDL_RenderFillRect(ren, &sw);
                const std::string label = objectLabel(oid);
                const int textScale = MeasureTextWidth(2, label) <= r.w - 42 ? 2 : 1;
                DrawGameText(ren, r.x + 38, r.y + (r.h - textScale * 10) / 2, textScale, label);
            }
        }
        if (paletteCount > paletteViewRows) {
            SDL_Rect track{panelX + sideW - 8, paletteStartY, 8, paletteViewRows * paletteRowH - 8};
            SDL_SetRenderDrawColor(ren, 40, 46, 62, 255);
            SDL_RenderFillRect(ren, &track);
            const int thumbH = std::max(16, (track.h * paletteViewRows) / std::max(1, paletteCount));
            const int thumbY = track.y + ((track.h - thumbH) * paletteScroll) / std::max(1, paletteCount - paletteViewRows);
            SDL_Rect thumb{track.x, thumbY, track.w, thumbH};
            if(UnifiedMenu::enabled())UnifiedMenu::scrollbar(ren,track,thumb);
            else {SDL_SetRenderDrawColor(ren,120,150,210,255);SDL_RenderFillRect(ren,&thumb);}
        }


        if (showTouchPauseButton && !paused) {
            editorPauseBlur.reset();
            if (pauseSceneActive) {
                editorTouchBlur.capture(ren,editorPauseScene,ModalBackdrop::Profile::TouchControls);
                canvas.prepare();
                SDL_SetTextureBlendMode(editorPauseScene,SDL_BLENDMODE_NONE);
                SDL_RenderTexture(ren,editorPauseScene,(const SDL_FRect*)nullptr,(const SDL_FRect*)nullptr);
            } else editorTouchBlur.reset();
            TouchPauseButton::draw(ren, touchPauseButton, menuScript.control("pause").label,
                editorIcons.pause(), &editorTouchBlur);
        } else editorTouchBlur.reset();
        if(pauseSceneActive&&!paused&&!showTouchPauseButton) {
            canvas.prepare();
            SDL_SetTextureBlendMode(editorPauseScene,SDL_BLENDMODE_NONE);
            SDL_RenderTexture(ren,editorPauseScene,(const SDL_FRect*)nullptr,(const SDL_FRect*)nullptr);
        }

        if (paused) {
            if (pauseSceneActive) {
                const bool blurred=editorPauseBlur.capture(ren,editorPauseScene,UnifiedMenu::enabled()?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal);
                canvas.prepare();
                if (UnifiedMenu::enabled() || !blurred || !editorPauseBlur.draw(ren)) {
                    SDL_SetTextureBlendMode(editorPauseScene,SDL_BLENDMODE_NONE);
                    SDL_RenderTexture(ren,editorPauseScene,(const SDL_FRect*)nullptr,(const SDL_FRect*)nullptr);
                }
            }
            if (!UnifiedMenu::enabled()) {
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ren, 0, 0, 0, 180);
                SDL_Rect dim{0, 0, winW, winH};
                SDL_RenderFillRect(ren, &dim);
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            }

            UnifiedMenu::ScopedSkin editorPauseSkin(ren,&editorPauseBlur);
            skin.draw(ren,fixedPause.frame,false,true);
            ScopedTextScale editorPauseText(fixedPause.contentScale);
            DrawGameText(ren, pausePanel.x + (pausePanel.w - MeasureTextWidth(3, menuScript.title)) / 2, pausePanel.y + pauseU(16), 3, menuScript.title);
            const std::string notice = SDL_GetTicks() < statusUntil ? statusText : menuScript.text("autosave");
            DrawGameText(ren, pausePanel.x + (pausePanel.w - MeasureTextWidth(1, notice)) / 2, pausePanel.y + pauseU(52), 1, notice);
            const char* labels[4] = {menuScript.control(pauseIds[0]).label.c_str(), menuScript.control(pauseIds[1]).label.c_str(), menuScript.control(pauseIds[2]).label.c_str(), menuScript.control(pauseIds[3]).label.c_str()};
            for (int i = 0; i < 4; ++i) {
                const SDL_Rect rect = editorAnimations.drawRect(i, pauseBtns[i], UiHoverInput::allowsKeyboardSelection() && i == pauseSel, win, winW, winH);
                skin.draw(ren, rect, UiHoverInput::allowsKeyboardSelection() && i == pauseSel);
                const int labelScale = pauseButtonW < 200 ? 1 : 2;
                if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,rect,UnifiedMenu::forAction(menuScript.control(pauseIds[i]).action,"",labels[i]),labels[i],labelScale);
                else DrawGameText(ren, rect.x + (rect.w - MeasureTextWidth(labelScale, labels[i])) / 2,
                    rect.y + (rect.h - MeasureTextHeight(labelScale)) / 2, labelScale, labels[i]);
            }
        }
        if (SDL_GetTicks() >= nextAutosave) {
            nextAutosave = SDL_GetTicks() + 15000;
            if (snapshot() != savedSnapshot) saveEditor(false, true);
        }
        AudioSystem::pumpEventSfx();
        SDL_RenderPresent(ren); IosAppSleep::framePresented();
        SDL_Delay(16);
    }

    if (editorPauseScene) SDL_DestroyTexture(editorPauseScene);
    if (snapshot() != savedSnapshot) saveEditor(false, true);
    if (editorEntities) SDL_DestroyTexture(editorEntities);
    if (blocksTex) SDL_DestroyTexture(blocksTex);
    return savedPath;
}

std::string localLevelsFolderPath() {
    const std::string base = GetAppSaveRootPath();
    std::filesystem::path dir = std::filesystem::path(base) / "local levels";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.string();
}

} // namespace

std::string OpenLocalLevelEditorForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& initialPath, bool* playRequested,
                                       bool androidPauseButtonEnabled) {
    return RunLocalLevelEditor(win, ren, initialPath, "", -1, -1, playRequested, androidPauseButtonEnabled);
}

std::string PromptAuthenticatorCode(SDL_Window* win, SDL_Renderer* ren) {
    CancelNativeTextOverlay(ren);
    return RunLocalLevelRenamePrompt(win, ren, "", "Authenticator or recovery code", "Code: ", true);
}

std::string PromptSaveBackupPassword(SDL_Window* win, SDL_Renderer* ren, const std::string& title) {
    CancelNativeTextOverlay(ren);
    return RunLocalLevelRenamePrompt(win, ren, "", title, "Password: ", true);
}

std::string PromptLocalServerAddressForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& initialAddress, SDL_Texture* background) {
    CancelNativeTextOverlay(ren);
    return RunLocalLevelRenamePrompt(win,ren,initialAddress,"Local Server Address","Address: ",false,background);
}
std::string PromptLevelSearchForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& initialQuery, SDL_Texture* background) {
    CancelNativeTextOverlay(ren);
    return RunLocalLevelRenamePrompt(win, ren, initialQuery, "Search Online Levels", "Search: ", false, background);
}

std::string RenameLocalLevelForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& path, std::string& status) {
    CancelNativeTextOverlay(ren);
    std::string initial = std::filesystem::path(path).stem().string();
    std::replace(initial.begin(), initial.end(), '_', ' ');
    const auto name = RunLocalLevelRenamePrompt(win, ren, initial);
    if (name.empty()) { status = "Rename cancelled."; return {}; }
    std::string renamed;
    if (!LocalLevelEdits::renameFile(path, name, renamed, status)) return {};
    if (renamed == path) { status = "Name unchanged."; return renamed; }
    ClearLocalLevelVerification(path);
    ClearLocalLevelVerification(renamed);
    status = "Local level renamed.";
    return renamed;
}

bool ResizeLocalLevelForMenu(SDL_Window* win, SDL_Renderer* ren, const std::string& path, std::string& status, SDL_Texture* background) {
    CancelNativeTextOverlay(ren);
    TileMap map;
    std::vector<ObjectInstance> objects;
    LevelMeta meta;
    if (!loadLevelBNNLVL(path, map, objects, meta)) { status = "Could not open this local level."; return false; }
    const auto draft = RunGrowLevelPrompt(win, ren, map.w, map.h, true, background);
    if (!draft.accepted) { status = "Resize cancelled."; return false; }
    LocalLevelEdits::ResizePlan plan;
    if (!LocalLevelEdits::planResize(map, objects, draft.width, draft.height, plan)) {
        status = "Could not resize this level. Dimensions must be 5-400 tiles.";
        return false;
    }
    if (plan.croppedTiles || plan.croppedObjects) {
        const std::string message = "Resize to " + std::to_string(draft.width) + " x " + std::to_string(draft.height) +
            " tiles? This removes " + std::to_string(plan.croppedTiles) + " tiles and " + std::to_string(plan.croppedObjects) +
            " objects beyond the new right and bottom edges.";
        const SDL_MessageBoxButtonData buttons[]{{SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Resize"}};
        SDL_MessageBoxData dialog{};
        dialog.flags = SDL_MESSAGEBOX_WARNING;
        dialog.window = win;
        dialog.title = "Crop Local Level";
        dialog.message = message.c_str();
        dialog.numbuttons = 2;
        dialog.buttons = buttons;
        int choice = 0;
        if (!SDL_ShowMessageBox(&dialog, &choice) || choice != 1) { status = "Resize cancelled."; return false; }
    }
    if (writeLocalLevelFile(plan.tiles, draft.width, draft.height, path, plan.objects, meta).empty()) {
        status = "Could not save the resized level. The original file was kept.";
        return false;
    }
    status = "Resized to " + std::to_string(draft.width) + " x " + std::to_string(draft.height) + " tiles. Verification cleared.";
    return true;
}

namespace {

std::string RunLocalLevelRenamePrompt(SDL_Window* win, SDL_Renderer* ren, const std::string& initialName,
    const std::string& requestedTitle, const std::string& requestedLabel, bool password, SDL_Texture* background) {
    ModalBackdrop inputBlur;
    if(UnifiedMenu::enabled()) {
        if(background)inputBlur.capture(ren,background,ModalBackdrop::Profile::GlassButtons,true);
        else inputBlur.captureCurrent(ren,ModalBackdrop::Profile::GlassButtons,true);
    }
    EditorCanvas canvas(ren);
    ScopedTextScale logicalText(1.f);
    const int menuPad=UiScale::preferences.menu;
    const auto menuScript = MenuScript::view(ReadTextFile("assets/menus/editorinput.menu"));
    const auto title = requestedTitle.empty() ? menuScript.title : requestedTitle;
    const auto fieldLabel = requestedLabel.empty() ? menuScript.text("field") : requestedLabel;

    std::string name = initialName;
    EditorSkin skin(ren);
    bool accepted = false;
    bool running = true;
    bool textInputActive = false;
    bool replaceName = true;
    auto trimSpaces = [](std::string s) {
        while (!s.empty() && std::isspace((unsigned char)s.front())) s.erase(s.begin());
        while (!s.empty() && std::isspace((unsigned char)s.back())) s.pop_back();
        return s;
    };
    auto setTextInput = [&](bool active, const SDL_Rect* focus = nullptr) {
        if (active == textInputActive) return;
        textInputActive = active;
        if (active) {
            if (password) {
                const auto props = SDL_CreateProperties();
                SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER, SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN);
                SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
                SDL_StartTextInputWithProperties(win, props);
                SDL_DestroyProperties(props);
            } else SDL_StartTextInput(win);
            if (focus) {const auto rect=canvas.windowRect(*focus);SDL_SetTextInputArea(win,&rect,0);}
        } else {
            SDL_SetTextInputArea(win, nullptr, 0);
            SDL_StopTextInput(win);
        }
    };
    // Downsample the underlying menu into a small texture, then upscale
    // with linear sampling. No CPU readback or full-resolution blur passes.
    SDL_Texture* blurred = nullptr;
    if (background && !UnifiedMenu::enabled()) {
        float width = 0, height = 0;
        if (SDL_GetTextureSize(background, &width, &height)) {
            blurred = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET,
                std::max(1, static_cast<int>(width / 20)), std::max(1, static_cast<int>(height / 20)));
            if (blurred) {
                auto* previous = SDL_GetRenderTarget(ren);
                if (SDL_SetRenderTarget(ren, blurred)) {
                    SDL_SetRenderLogicalPresentation(ren, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
                    SDL_SetRenderViewport(ren, nullptr);
                    SDL_SetRenderClipRect(ren, nullptr);
                    SDL_SetRenderScale(ren, 1.0f, 1.0f);
                    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
                    SDL_RenderClear(ren);
                    SDL_RenderTexture(ren, background, static_cast<const SDL_FRect*>(nullptr), nullptr);
                    SDL_SetRenderTarget(ren, previous);
                    SDL_SetTextureScaleMode(blurred, SDL_SCALEMODE_LINEAR);
                } else { SDL_DestroyTexture(blurred); blurred = nullptr; }
            }
        }
    }
    setTextInput(true);
    while (running) {
        int winW = 0, winH = 0;
        getWindowSizeInPixelsCompat(win, winW, winH);
        const int physicalW=winW,physicalH=winH;
        const auto fixed=UiScale::fixedWindow(winW,winH,int(menuScript.number("panel_width")),int(menuScript.number("panel_height")),
            1.f,UiScale::multiplier(UiScale::preferences.percent),UiScale::preferences.edge+12,menuPad);
        const float scale=fixed.contentScale;
        SDL_SetRenderScale(ren,scale,scale);
        winW=std::max(1,int(winW/scale));winH=std::max(1,int(winH/scale));
        SDL_Rect panel{winW / 2 - (int)menuScript.number("panel_width") / 2, winH / 2 - (int)menuScript.number("panel_height") / 2, (int)menuScript.number("panel_width"), (int)menuScript.number("panel_height")};
        SDL_Rect rowName{panel.x + 20, panel.y + 66, panel.w - 40, 40};
        SDL_Rect okBtn{panel.x + 80, panel.y + 148, 150, 42};
        SDL_Rect cancelBtn{panel.x + 290, panel.y + 148, 150, 42};
        auto activateRename = [&]() {
            if (!password) name = trimSpaces(name);
            accepted = !name.empty();
            running = false;
        };
        setTextInput(true, &rowName);
        const auto imeRect=canvas.windowRect(rowName); SDL_SetTextInputArea(win,&imeRect,0);
        SDL_Event e;
        while (IosAppSleep::pollEvent(&e)) {
            canvas.mouseEvent(e);
            if (e.type == SDL_QUIT) { SDL_PushEvent(&e); running = false; break; }
            if (e.type == SDL_TEXTINPUT
#if defined(SDL_EVENT_TEXT_INPUT)
                || e.type == SDL_EVENT_TEXT_INPUT
#endif
            ) {
                if (replaceName) { name.clear(); replaceName = false; }
                const size_t limit = password ? 256 : 64;
                const std::string text = e.text.text ? e.text.text : "";
                size_t count = std::min(text.size(), limit - std::min(limit, name.size()));
                while (count && count < text.size() && (static_cast<unsigned char>(text[count]) & 0xc0) == 0x80) --count;
                name.append(text, 0, count);
                continue;
            }
            if (e.type == SDL_KEYDOWN && e.key.repeat == 0) {
                if (e.key.key == SDLK_ESCAPE || e.key.key == SDLK_AC_BACK) { running = false; break; }
                if ((e.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) && e.key.key == SDLK_a) { replaceName = true; continue; }
                if (e.key.key == SDLK_END || e.key.key == SDLK_RIGHT) { replaceName = false; continue; }
                if (e.key.key == SDLK_BACKSPACE || e.key.key == SDLK_DELETE) {
                    if (replaceName) name.clear();
                    else if (!name.empty()) {
                        size_t pos = name.size() - 1;
                        while (pos && ((unsigned char)name[pos] & 0xc0) == 0x80) --pos;
                        name.erase(pos);
                    }
                    replaceName = false;
                    continue;
                }
                if (e.key.key == SDLK_RETURN || e.key.key == SDLK_KP_ENTER) {
                    if (!password) name = trimSpaces(name);
                    accepted = !name.empty();
                    running = false;
                    break;
                }
            }
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_EAST || e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) { running = false; break; }
                if (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH || e.gbutton.button == SDL_GAMEPAD_BUTTON_START) { activateRename(); break; }
            }
            if (e.type == SDL_EVENT_FINGER_DOWN) {
                SDL_Point point{(int)(e.tfinger.x * winW), (int)(e.tfinger.y * winH)};
                if (SDL_PointInRect(&point, &okBtn)) { activateRename(); break; }
                if (SDL_PointInRect(&point, &cancelBtn)) { running = false; break; }
            }
            if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID) {
                SDL_Point pt{(int)e.button.x, (int)e.button.y};
                if (SDL_PointInRect(&pt, &okBtn)) {
                    if (!password) name = trimSpaces(name);
                    accepted = !name.empty();
                    running = false;
                    break;
                }
                if (SDL_PointInRect(&pt, &cancelBtn)) {
                    running = false;
                    break;
                }
            }
        }
        SDL_SetRenderScale(ren,1,1);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if(UnifiedMenu::enabled())inputBlur.drawOriginal(ren);
        UnifiedMenu::ScopedSkin inputSkin(ren,&inputBlur);
        if (blurred) {
            SDL_RenderTexture(ren, blurred, static_cast<const SDL_FRect*>(nullptr), nullptr);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 112);
            const SDL_Rect dim{0, 0, physicalW, physicalH};
            SDL_RenderFillRect(ren, &dim);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }
        const auto outer=fixed.frame;
        SDL_SetRenderDrawColor(ren, 30, 34, 44, 255);
        skin.draw(ren, outer, false, true);
        SDL_SetRenderDrawColor(ren, 200, 210, 230, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &outer);
        SDL_SetRenderScale(ren,scale,scale);
        const int titleScale = MeasureTextWidth(3, title) <= panel.w - 40 ? 3 : 2;
        DrawGameText(ren, panel.x + 20, panel.y + 20, titleScale, title);
        SDL_SetRenderDrawColor(ren, 68, 98, 158, 255);
        skin.draw(ren, rowName, true);
        SDL_SetRenderDrawColor(ren, 220, 225, 235, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &rowName);
        {const auto value=fieldLabel + (password ? std::string(std::min<size_t>(name.size(), 24), '*') : name); ScopedTextScale fitted(FitTextMultiplier(2,value,rowName.w-20,rowName.h-8)); DrawGameText(ren,rowName.x+10,rowName.y+(rowName.h-MeasureTextHeight(2))/2,2,value); }
        SDL_SetRenderDrawColor(ren, 55, 95, 70, 255);
        skin.draw(ren, okBtn);
        SDL_SetRenderDrawColor(ren, 205, 235, 210, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &okBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,okBtn,UnifiedMenu::Icon::Check,menuScript.control("ok").label);
        else DrawGameText(ren, okBtn.x + 48, okBtn.y + 12, 2, menuScript.control("ok").label);
        SDL_SetRenderDrawColor(ren, 80, 55, 70, 255);
        skin.draw(ren, cancelBtn);
        SDL_SetRenderDrawColor(ren, 235, 205, 210, 255);
        if (!UnifiedMenu::enabled()) SDL_RenderDrawRect(ren, &cancelBtn);
        if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,cancelBtn,UnifiedMenu::Icon::Close,menuScript.control("cancel").label);
        else DrawGameText(ren, cancelBtn.x + 34, cancelBtn.y + 12, 2, menuScript.control("cancel").label);
        AudioSystem::pumpEventSfx();
        SDL_RenderPresent(ren); IosAppSleep::framePresented();
        SDL_Delay(16);
    }
    setTextInput(false);
    if (blurred) SDL_DestroyTexture(blurred);
    if (accepted) return name;
    if (password && !name.empty()) crypto_wipe(name.data(), name.size());
    return {};
}

GrowLevelPromptResult RunGrowLevelPrompt(SDL_Window* win, SDL_Renderer* ren, int currentW, int currentH, bool allowShrink, SDL_Texture* background) {
    const auto menuScript = MenuScript::view(ReadTextFile("assets/menus/editorresize.menu"));
    ModalBackdrop backdrop;
    if(background)backdrop.capture(ren,background,UnifiedMenu::enabled()?ModalBackdrop::Profile::GlassButtons:ModalBackdrop::Profile::Modal,UnifiedMenu::enabled());
    else if(UnifiedMenu::enabled())backdrop.captureCurrent(ren,ModalBackdrop::Profile::GlassButtons,true);
    else backdrop.capture(ren,SDL_GetRenderTarget(ren));
    EditorCanvas canvas(ren);
    EditorSkin skin(ren);

    GrowLevelPromptResult out;
    out.width = allowShrink ? std::clamp(currentW, 5, 400) : currentW;
    out.height = allowShrink ? std::clamp(currentH, 5, 400) : currentH;
    bool running = true;
    int selectedRow = 0;
    auto clampW = [&](int v) { return std::clamp(v, allowShrink ? 5 : currentW, allowShrink ? 400 : std::max(400, currentW)); };
    auto clampH = [&](int v) { return std::clamp(v, allowShrink ? 5 : currentH, allowShrink ? 400 : std::max(400, currentH)); };
    auto adjust = [&](int button, int count) {
        selectedRow = button / 2;
        const int delta = (button % 2 == 0 ? -count : count);
        if (selectedRow == 0) out.width = clampW(out.width + delta);
        else out.height = clampH(out.height + delta);
    };
    auto acceptGrow = [&]() {
        out.accepted = (out.width != currentW || out.height != currentH);
        running = false;
    };

    enum class Input { None, Mouse, Touch, Keyboard, Gamepad };
    Input heldInput = Input::None;
    int heldButton = -1;
    Uint64 heldDevice = 0, heldControl = 0;
    ResizeHoldRepeat repeat;
    auto stopHold = [&]() { repeat.cancel(); heldInput = Input::None; heldButton = -1; };
    auto beginHold = [&](int button, Input input, Uint64 device, Uint64 control) {
        if (heldInput != Input::None) return;
        heldInput = input;
        heldButton = button;
        heldDevice = device;
        heldControl = control;
        UiClickRelease::request();
        if (button < 4) {
            adjust(button, 1);
            repeat.start(SDL_GetTicks());
        }
    };
    auto matches = [&](Input input, Uint64 device, Uint64 control) {
        return heldInput == input && heldDevice == device && heldControl == control;
    };
    IosAppSleep::Hook sleepHook([&](bool asleep) { if (asleep) stopHold(); });
    ScopedTextScale logicalText(1.f);
    const int menuPad=UiScale::preferences.menu;
    const int panelW = std::max(520, (int)menuScript.number("panel_width"));
    const int panelH = std::max(280, (int)menuScript.number("panel_height"));
    while (running) {
        int winW = 0, winH = 0;
        getWindowSizeInPixelsCompat(win, winW, winH);
        // Keep a comfortable, proportional touch target size on phones and
        // HiDPI desktops; all hit testing uses the same logical coordinates.
        const float base=std::min(winW/float(panelW+80),winH/float(panelH+60));
        const auto fixed=UiScale::fixedWindow(winW,winH,panelW,panelH,base,base*UiScale::multiplier(UiScale::preferences.percent),UiScale::preferences.edge+12,menuPad);
        const float scale=fixed.contentScale;
        SDL_SetRenderScale(ren, scale, scale);
        const int uiW = (int)(winW / scale), uiH = (int)(winH / scale);
        const SDL_Rect panel{(uiW - panelW) / 2, (uiH - panelH) / 2, panelW, panelH};
        const SDL_Rect rowW{panel.x + 20, panel.y + 64, panel.w - 40, 48};
        const SDL_Rect rowH{panel.x + 20, panel.y + 120, panel.w - 40, 48};
        const SDL_Rect buttons[] {
            {rowW.x + rowW.w - 116, rowW.y + 3, 52, 42},
            {rowW.x + rowW.w - 58, rowW.y + 3, 52, 42},
            {rowH.x + rowH.w - 116, rowH.y + 3, 52, 42},
            {rowH.x + rowH.w - 58, rowH.y + 3, 52, 42},
            {panel.x + panel.w / 2 - 180, panel.y + panel.h - 62, 160, 46},
            {panel.x + panel.w / 2 + 20, panel.y + panel.h - 62, 160, 46}
        };
        auto pointerDown = [&](SDL_Point point, Input input, Uint64 device, Uint64 control) {
            if (heldInput != Input::None) return;
            for (int i = 0; i < 6; ++i) {
                if (SDL_PointInRect(&point, &buttons[i])) {
                    beginHold(i, input, device, control);
                    return;
                }
            }
            if (SDL_PointInRect(&point, &rowW)) selectedRow = 0;
            else if (SDL_PointInRect(&point, &rowH)) selectedRow = 1;
        };
        auto pointerMove = [&](SDL_Point point) {
            if (heldButton >= 0 && !SDL_PointInRect(&point, &buttons[heldButton])) stopHold();
        };
        auto pointerUp = [&](SDL_Point point) {
            const int button = heldButton;
            stopHold();
            if (button == 4 && SDL_PointInRect(&point, &buttons[4])) acceptGrow();
            if (button == 5 && SDL_PointInRect(&point, &buttons[5])) running = false;
        };

        SDL_Event e;
        while (IosAppSleep::pollEvent(&e)) {
            if (e.type == SDL_QUIT || e.type == SDL_EVENT_TERMINATING) { SDL_PushEvent(&e); running = false; break; }
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST || e.type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
                e.type == SDL_EVENT_DID_ENTER_BACKGROUND || e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED ||
                e.type == SDL_EVENT_WINDOW_RESIZED) { stopHold(); continue; }
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                const auto key = e.key.key;
                if (key == SDLK_ESCAPE || key == SDLK_AC_BACK) { running = false; break; }
                if (key == SDLK_UP || key == SDLK_DOWN || key == SDLK_TAB) {
                    stopHold(); selectedRow = 1 - selectedRow; continue;
                }
                if (key == SDLK_RETURN || key == SDLK_KP_ENTER) { UiClickRelease::request(); acceptGrow(); break; }
                if (key == SDLK_PAGEUP || key == SDLK_PAGEDOWN) {
                    stopHold(); UiClickRelease::request(); adjust(selectedRow * 2 + (key == SDLK_PAGEUP), 10); continue;
                }
                if (key == SDLK_LEFT || key == SDLK_MINUS || key == SDLK_KP_MINUS)
                    beginHold(selectedRow * 2, Input::Keyboard, e.key.which, e.key.scancode);
                else if (key == SDLK_RIGHT || key == SDLK_EQUALS || key == SDLK_PLUS || key == SDLK_KP_PLUS)
                    beginHold(selectedRow * 2 + 1, Input::Keyboard, e.key.which, e.key.scancode);
            } else if (e.type == SDL_EVENT_KEY_UP && matches(Input::Keyboard, e.key.which, e.key.scancode)) stopHold();
            if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                const auto button = e.gbutton.button;
                if (button == SDL_GAMEPAD_BUTTON_EAST || button == SDL_GAMEPAD_BUTTON_BACK) { running = false; break; }
                if (button == SDL_GAMEPAD_BUTTON_DPAD_UP || button == SDL_GAMEPAD_BUTTON_DPAD_DOWN) {
                    stopHold(); selectedRow = 1 - selectedRow;
                }
                if (button == SDL_GAMEPAD_BUTTON_DPAD_LEFT || button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT)
                    beginHold(selectedRow * 2 + (button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT), Input::Gamepad, e.gbutton.which, button);
                if (button == SDL_GAMEPAD_BUTTON_SOUTH || button == SDL_GAMEPAD_BUTTON_START) { UiClickRelease::request(); acceptGrow(); break; }
            } else if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && matches(Input::Gamepad, e.gbutton.which, e.gbutton.button)) stopHold();
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && heldInput == Input::Gamepad && heldDevice == e.gdevice.which) stopHold();

            if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION ||
                e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
                const SDL_Point point{(int)(e.tfinger.x * uiW), (int)(e.tfinger.y * uiH)};
                const auto device = e.tfinger.touchID, finger = e.tfinger.fingerID;
                if (e.type == SDL_EVENT_FINGER_DOWN) pointerDown(point, Input::Touch, device, finger);
                else if (matches(Input::Touch, device, finger)) {
                    if (e.type == SDL_EVENT_FINGER_MOTION) pointerMove(point);
                    else if (e.type == SDL_EVENT_FINGER_UP) pointerUp(point);
                    else stopHold();
                }
            }
            canvas.mouseEvent(e);
            if ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) &&
                e.button.button == SDL_BUTTON_LEFT && e.button.which != SDL_TOUCH_MOUSEID) {
                const SDL_Point point{(int)e.button.x, (int)e.button.y};
                if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
                    // Switching to the pointer cancels any keyboard/controller hold.
                    stopHold();pointerDown(point, Input::Mouse, e.button.which, e.button.button);
                }
                else if (matches(Input::Mouse, e.button.which, e.button.button)) pointerUp(point);
            } else if (e.type == SDL_EVENT_MOUSE_MOTION && heldInput == Input::Mouse && e.motion.which == heldDevice) {
                pointerMove({(int)e.motion.x, (int)e.motion.y});
            } else if (e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE && heldInput == Input::Mouse) stopHold();
            if (e.type == SDL_EVENT_MOUSE_WHEEL && heldInput == Input::None) {
                if (selectedRow == 0) out.width = clampW(out.width + e.wheel.y);
                else out.height = clampH(out.height + e.wheel.y);
            }
            if (!running) break;
        }
        if (!running) break;
        if (heldButton >= 0 && heldButton < 4) {
            const int count = repeat.poll(SDL_GetTicks());
            if (count) adjust(heldButton, count);
        }

        // Draw the blurred menu with its usual presentation underneath the modal.
        SDL_SetRenderScale(ren, 1, 1);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (UnifiedMenu::enabled()) backdrop.drawOriginal(ren);
        else if (auto* texture = backdrop.texture()) {
            const SDL_Rect dst = computePresentRect(winW, winH, backdrop.sourceWidth(), backdrop.sourceHeight());
            SDL_RenderTexture(ren,texture,static_cast<const SDL_Rect*>(nullptr),&dst);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 92);
            const SDL_Rect dim{0, 0, winW, winH};
            SDL_RenderFillRect(ren, &dim);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        }
        UnifiedMenu::ScopedSkin growSkin(ren,&backdrop);
        SDL_SetRenderDrawColor(ren,30,34,44,255);
        skin.draw(ren,fixed.frame,false,true);
        SDL_SetRenderScale(ren,scale,scale);
        const auto title = allowShrink ? menuScript.title : menuScript.text("grow_title");
        DrawGameText(ren, panel.x + (panel.w - MeasureTextWidth(3, title)) / 2, panel.y + 20, 3, title);
        auto drawRow = [&](const SDL_Rect& r, bool selected, const std::string& label) {
            SDL_SetRenderDrawColor(ren, selected ? 68 : 50, selected ? 98 : 72, selected ? 158 : 108, 255);
            skin.draw(ren, r, selected);
            if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,r,UnifiedMenu::Icon::Grid,label,2,255,true);
            else DrawGameText(ren, r.x + 14, r.y + 14, 2, label);
        };
        auto drawButton = [&](int index, const std::string& label) {
            const auto& r = buttons[index];
            SDL_SetRenderDrawColor(ren, 44, 60, 92, 255);
            skin.draw(ren, r, heldButton == index);
            if (UnifiedMenu::enabled()) UnifiedMenu::label(ren,r,index<4?(index%2==0?UnifiedMenu::Icon::Minus:UnifiedMenu::Icon::Plus):
                index==4?UnifiedMenu::Icon::Check:UnifiedMenu::Icon::Close,label);
            else DrawGameText(ren, r.x + (r.w - MeasureTextWidth(2, label)) / 2, r.y + (r.h - 20) / 2, 2, label);
        };
        drawRow(rowW, selectedRow == 0, menuScript.text("width") + std::to_string(out.width));
        drawRow(rowH, selectedRow == 1, menuScript.text("height") + std::to_string(out.height));
        for (int i = 0; i < 4; ++i) {
            const auto& label = menuScript.control(i % 2 == 0 ? "decrease" : "increase").label;
            drawButton(i, label.empty() ? (i % 2 == 0 ? "-" : "+") : label);
        }
        if (allowShrink) DrawGameText(ren, panel.x + 22, panel.y + 175, 1, menuScript.text("instructions"));
        DrawGameText(ren, panel.x + 22, panel.y + 190, 1, menuScript.text("hold_hint"));
        drawButton(4, allowShrink ? menuScript.control("apply").label : menuScript.control("grow").label);
        drawButton(5, menuScript.control("cancel").label);
        AudioSystem::pumpEventSfx();
        SDL_RenderPresent(ren); IosAppSleep::framePresented();
        SDL_Delay(16);
    }
    return out;
}

}

std::string buildGameLevelUploadUrl(const std::string& base,
                                        const std::string& levelId) {
    std::string u = base;
    while (!u.empty() && u.back() == '/') u.pop_back();
    u += "/levels/" + sanitizeFilePart(levelId) + ".json";

    return u;
}

bool resolveAccountUsernameFromToken(const std::string& authToken, std::string& accountUsernameOut) {
    accountUsernameOut.clear();
    if (authToken.empty()) return false;
    std::string serverBase = GetLevelServerUrl();
    while (!serverBase.empty() && serverBase.back() == '/') serverBase.pop_back();
    if (serverBase.empty()) return false;

#if defined(HAVE_CURL) && HAVE_CURL

    CURL* curl = curl_easy_init();
    if (curl) {
        const std::string url = serverBase + "/api/auth/lookup";
        nlohmann::json req;
        req["idToken"] = authToken;
        const std::string body = req.dump();
        struct curl_slist* headers = nullptr;
        headers = curl_slist_append(headers, "Content-Type: application/json");
        const std::string authorization = "Authorization: Bearer " + authToken;
        headers = curl_slist_append(headers, authorization.c_str());
        std::string respBody;
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
        curl_easy_setopt(curl, CURLOPT_TIMEOUT, 10L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, PLATFORMER_CLIENT_USER_AGENT);
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
            +[](char* ptr, size_t size, size_t nmemb, void* userdata) -> size_t {
                std::string* out = static_cast<std::string*>(userdata);
                out->append(ptr, size * nmemb);
                return size * nmemb;
            });
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
        const CURLcode rc = PerformNetworkRequest(curl, &respBody);
        long code = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        if (rc == CURLE_OK && code >= 200 && code < 300) {
            try {
                const nlohmann::json resp = nlohmann::json::parse(respBody);
                if (resp.is_object() && resp.contains("users") && resp["users"].is_array() && !resp["users"].empty()) {
                    const nlohmann::json& user = resp["users"][0];
                    std::string candidate;
                    if (user.contains("displayName") && user["displayName"].is_string()) {
                        candidate = user["displayName"].get<std::string>();
                    }
                    if (candidate.empty() && user.contains("email") && user["email"].is_string()) {
                        const std::string email = user["email"].get<std::string>();
                        const std::size_t atPos = email.find('@');
                        candidate = (atPos == std::string::npos) ? email : email.substr(0, atPos);
                    }
                    candidate = sanitizeFilePart(candidate);
                    if (!candidate.empty()) {
                        accountUsernameOut = candidate;
                        return true;
                    }
                }
            } catch (...) {}
        }
    }
#endif

#if defined(__ANDROID__)
    {
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (env) {
            jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
            if (cls) {
                jmethodID mid = env->GetStaticMethodID(
                    cls, "gameServerLookupAccount",
                    "(Ljava/lang/String;Ljava/lang/String;I)Ljava/lang/String;");
                if (mid) {
                    jstring jApi = env->NewStringUTF(serverBase.c_str());
                    jstring jToken = env->NewStringUTF(authToken.c_str());
                    jobject jRespObj = PerformJavaNetworkObject(env, cls, mid, {jApi, jToken}, (jint)10000);
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    if (jApi) env->DeleteLocalRef(jApi);
                    if (jToken) env->DeleteLocalRef(jToken);
                    std::string respBody;
                    if (jRespObj) {
                        jstring jResp = static_cast<jstring>(jRespObj);
                        const char* cResp = env->GetStringUTFChars(jResp, nullptr);
                        if (cResp) {
                            respBody = cResp;
                            env->ReleaseStringUTFChars(jResp, cResp);
                        }
                        env->DeleteLocalRef(jRespObj);
                    }
                    env->DeleteLocalRef(cls);
                    if (!respBody.empty()) {
                        try {
                            const nlohmann::json resp = nlohmann::json::parse(respBody);
                            if (resp.is_object() && resp.contains("users") && resp["users"].is_array() && !resp["users"].empty()) {
                                const nlohmann::json& user = resp["users"][0];
                                std::string candidate;
                                if (user.contains("displayName") && user["displayName"].is_string()) {
                                    candidate = user["displayName"].get<std::string>();
                                }
                                if (candidate.empty() && user.contains("email") && user["email"].is_string()) {
                                    const std::string email = user["email"].get<std::string>();
                                    const std::size_t atPos = email.find('@');
                                    candidate = (atPos == std::string::npos) ? email : email.substr(0, atPos);
                                }
                                candidate = sanitizeFilePart(candidate);
                                if (!candidate.empty()) {
                                    accountUsernameOut = candidate;
                                    return true;
                                }
                            }
                        } catch (...) {}
                    }
                } else {
                    if (env->ExceptionCheck()) env->ExceptionClear();
                    env->DeleteLocalRef(cls);
                }
            } else if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    }
#endif

    return false;
}

std::string readLevelApiVersionIdFromConfig() {
    const std::string cfgText = ReadTextFile("assets/config.json");
    if (cfgText.empty()) return {};
    try {
        const nlohmann::json cfgJson = nlohmann::json::parse(cfgText);
        if (!cfgJson.is_object()) return {};
        auto jsonValueToString = [](const nlohmann::json& value) -> std::string {
            if (value.is_string()) return value.get<std::string>();
            if (value.is_number_integer()) return std::to_string(value.get<long long>());
            if (value.is_number_unsigned()) return std::to_string(value.get<unsigned long long>());
            if (value.is_number_float()) {
                std::ostringstream oss;
                oss << value.get<double>();
                return oss.str();
            }
            return std::string();
        };
        if (cfgJson.contains("level_api_version_id")) {
            const std::string versionId = jsonValueToString(cfgJson["level_api_version_id"]);
            if (!versionId.empty()) return versionId;
        }
        if (cfgJson.contains("version_id")) {
            const std::string versionId = jsonValueToString(cfgJson["version_id"]);
            if (!versionId.empty()) return versionId;
        }
    } catch (...) {}
    return {};
}

bool uploadLocalLevelToServer(const LevelEntry& level, std::string& statusText) {
    if (level.path.empty() || level.path == "__local_editor__") {
        statusText = "No local level selected.";
        return false;
    }
    if (isHttpUrl(level.path)) {
        statusText = "Only local levels can be uploaded.";
        return false;
    }
    if (!IsLocalLevelVerified(level.path)) {
        statusText = "Beat this level before uploading.";
        return false;
    }
    const std::string levelServerUrl = GetLevelServerUrl();
    if (levelServerUrl.empty()) {
        statusText = "Level server URL is not configured.";
        return false;
    }
    const bool localGuest=GetLocalServerPreferences().enabled;
    const std::string authToken = localGuest?std::string{}:GetLevelServerAuthToken();
    std::string accountUsernameRaw = localGuest?"LocalGuest":GetLevelServerAccountUsername();
    if (accountUsernameRaw.empty() && !authToken.empty()) {
        std::string resolvedUsername;
        if (resolveAccountUsernameFromToken(authToken, resolvedUsername) && !resolvedUsername.empty()) {
            accountUsernameRaw = resolvedUsername;
            SetLevelServerAccountUsername(accountUsernameRaw);
            SDL_Log("NET/UI: upload resolved username from token username=%s", accountUsernameRaw.c_str());
        }
    }
    if (accountUsernameRaw.empty()) {
        statusText = "Sign in before upload.";
        return false;
    }
    const std::string accountUsername = sanitizeFilePart(accountUsernameRaw);

    std::ifstream in(level.path, std::ios::binary);
    if (!in.is_open()) {
        statusText = "Could not open local level file.";
        return false;
    }
    std::string levelData((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (levelData.empty()) {
        statusText = "Local level file is empty.";
        return false;
    }

    const std::string levelName = sanitizeFilePart(level.label);
    const std::string levelId = accountUsername + "-" + levelName;
    const std::string levelApiVersionId = readLevelApiVersionIdFromConfig();
    const std::string uploadUrl = localGuest?levelServerUrl+"/api/local/upload":buildGameLevelUploadUrl(levelServerUrl, levelId);
    nlohmann::json payload;
    payload["name"] = level.label;
    payload["level_id"] = levelId;
    payload["owner"] = accountUsername;
    payload["source"] = "local";
    if (!levelApiVersionId.empty()) {
        payload["api_version_id"] = levelApiVersionId;
        payload["level_api_version_id"] = levelApiVersionId;
    }
    payload["data"] = levelData;
    payload["uploaded_at"] = (long long)std::time(nullptr);
    const std::string body = payload.dump();
    if(levelServerUrl==LocalServer::integratedUrl)
        return UploadIntegratedLevel(body,statusText);

    auto tryAndroidJavaUpload = [&]() -> bool {
#if defined(__ANDROID__)
        JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
        if (!env) return false;
        jclass cls = env->FindClass("com/Benno111/dorfplatformertimetravel/MainActivity");
        if (!cls) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            return false;
        }
        jmethodID mid = env->GetStaticMethodID(
            cls, "gameServerUploadLevel",
            "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;I)I");
        if (!mid) {
            if (env->ExceptionCheck()) env->ExceptionClear();
            env->DeleteLocalRef(cls);
            return false;
        }
        jstring jUrl = env->NewStringUTF(uploadUrl.c_str());
        jstring jBody = env->NewStringUTF(body.c_str());
        jstring jToken = env->NewStringUTF(authToken.c_str());
        jint code = PerformJavaNetworkInt(env, cls, mid, {jUrl, jBody, jToken}, (jint)15000);
        if (jToken) env->DeleteLocalRef(jToken);
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (jUrl) env->DeleteLocalRef(jUrl);
        if (jBody) env->DeleteLocalRef(jBody);
        env->DeleteLocalRef(cls);
        if (code >= 200 && code < 300) {
            statusText = localGuest?"Uploaded to local server.":"Uploaded as " + levelId + ".";
            SDL_Log("NET/UI: upload ok (Java) file=%s id=%s code=%d", level.path.c_str(), levelId.c_str(), (int)code);
            return true;
        }
        SDL_Log("NET/UI: upload failed (Java) file=%s id=%s code=%d", level.path.c_str(), levelId.c_str(), (int)code);
#endif
        return false;
    };

#if defined(HAVE_CURL) && HAVE_CURL
    CURL* curl = curl_easy_init();
    if (!curl) {
        if (tryAndroidJavaUpload()) return true;
        statusText = "Upload failed (curl init).";
        return false;
    }
    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/json");
    const std::string authorization = "Authorization: Bearer " + authToken;
    if(!authToken.empty()) headers = curl_slist_append(headers, authorization.c_str());
    curl_easy_setopt(curl, CURLOPT_URL, uploadUrl.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long)body.size());
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 5L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, PLATFORMER_CLIENT_USER_AGENT);
    std::string respBody;
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION,
        +[](char* ptr, size_t size, size_t count, void* data) -> size_t {
            auto& out = *static_cast<std::string*>(data);
            const size_t bytes = size * count;
            if (bytes <= 64 * 1024 - out.size()) out.append(ptr, bytes);
            return bytes;
        });
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &respBody);
    const CURLcode rc = PerformNetworkRequest(curl, &respBody);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (rc == CURLE_ABORTED_BY_CALLBACK) {
        statusText = "Upload cancelled.";
        return false;
    }
    if (rc != CURLE_OK || code < 200 || code >= 300) {
        if (code != 426 && tryAndroidJavaUpload()) return true;
        statusText = "Upload failed.";
        SDL_Log("NET/UI: upload failed file=%s code=%ld curl=%d", level.path.c_str(), code, (int)rc);
        return false;
    }
    statusText = localGuest?"Uploaded to local server.":"Uploaded as " + levelId + ".";
    SDL_Log("NET/UI: upload ok file=%s id=%s", level.path.c_str(), levelId.c_str());
    return true;
#else
    if (tryAndroidJavaUpload()) return true;
    (void)uploadUrl;
    (void)body;
    statusText = "Upload unavailable (curl disabled).";
    return false;
#endif
}
