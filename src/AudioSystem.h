#pragma once

#include <string>
#include <optional>
#include "IosBackgroundAudio.h"
#include "AudioQuality.h"

class AudioSystem {
public:
    AudioSystem() = default;
    ~AudioSystem();
    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    bool initialize(bool allowDriverFallback = true);
    const AudioQuality::Settings& quality() const { return quality_; }
    std::string qualityOutputDescription() const;
    AudioQuality::ReloadResult reloadQuality(AudioQuality::Settings requested);
    void shutdown();

    bool isReady() const;
    void setSleeping(bool sleeping);
    void setLoading(bool loading);
    bool isLoading() const { return loading_; }
    void updateGameplayPause(bool paused, float elapsedSeconds);
    void resetGameplayPause();

    void loadGlobalAssets();
    bool gameplayAssetsReady() const;
    void finishGameplayAssetLoading();
    void unloadGlobalAssets();

    void applyVolumes(bool muteAllAudio, int musicVolume, int sfxVolume);
    void setBackgroundAudioMode(IosBackgroundAudio::Mode mode);
    void applyMenuMusicToggle(bool menuMusicEnabled);
    void setLoopingEnabled(bool enabled);
    bool isLoopingEnabled() const;

    void loadLevelMusic(const std::string& musicPath);
    void unloadLevelMusic();
    void ensureLevelMusic(bool paused, bool deathSequenceActive, bool levelCompleteActive);

    void haltMusic();
    void haltAllChannels();

    static void pumpEventSfx();
    static void setEditorActive(bool active);

    void playCoinSfx();
    void playLoseSfx();
    void playBumperSfx();
    void playMessageSfx();
    int playVictorySfx();
    bool isChannelPlaying(int channel) const;

private:
    void applyOutputGain();
    void applyBackgroundAudioPolicy();
    IosBackgroundAudio::Mode backgroundAudioMode_ = IosBackgroundAudio::Mode::Mix;
    std::optional<IosBackgroundAudio::Mode> appliedBackgroundAudioMode_;
    bool loading_ = false, sleeping_ = false;
    bool editorActive_ = false, menuMusicRequested_ = false;
    float pauseGain_ = 1.0f;
    bool muted_ = false;
    int musicVolume_ = 128, sfxVolume_ = 128;
    AudioQuality::Settings quality_;
    std::string levelMusicPath_;
    bool musicHalted_ = false;
    struct Impl;
    Impl* impl_ = nullptr;
};
