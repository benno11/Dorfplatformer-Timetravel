#pragma once

#if defined(__ANDROID__)

#include <string>

namespace AndroidAudioBridge {

bool initialize(int maxStreams);
void shutdown();

void loadGlobalAssets();
void unloadGlobalAssets();

void applyVolumes(bool muteAllAudio, int musicVolume, int sfxVolume, float gameplayGain = 1.0f);
void applyMenuMusicToggle(bool menuMusicEnabled);
void setLoopingEnabled(bool enabled);

void loadLevelMusic(const std::string& musicPath);
void unloadLevelMusic();
void ensureLevelMusic(bool paused, bool deathSequenceActive, bool levelCompleteActive);

void haltMusic();
void haltAllChannels();

void playEventSfx(int event);
void playCoinSfx();
void playLoseSfx();
void playBumperSfx();
void playMessageSfx();
int playVictorySfx();
bool isChannelPlaying(int channel);

} // namespace AndroidAudioBridge

#endif
