#include "AudioSystem.h"
#include "SoundEvents.h"

namespace { AudioSystem* eventAudio = nullptr; }

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <vector>
#include <array>
#include <unordered_map>
#include <future>
#include <chrono>

#include <SDL3/SDL.h>

#ifndef PLATFORMER_HAS_SDL3_MIXER
#define PLATFORMER_HAS_SDL3_MIXER 0
#endif

#if PLATFORMER_HAS_SDL3_MIXER
#include <SDL3_mixer/SDL_mixer.h>
#define AUDIO_HAS_SDL3_MIXER 1
#else
#define AUDIO_HAS_SDL3_MIXER 0
#endif

#include "AssetPath.h"
#include "Platform.h"

#if defined(__ANDROID__)
#include "AndroidAudioBridge.h"
#endif

#if AUDIO_HAS_SDL3_MIXER
namespace {
struct Mix_Chunk { std::string path; float gain = 1.0f; bool uiSound = false; };
using Mix_Music = Mix_Chunk;

static MIX_Mixer* g_mix_mixer = nullptr;
static std::vector<MIX_Track*> g_mix_channels;
static MIX_Track* g_mix_music_track = nullptr;
static bool g_mix_initialized = false;
static int g_mix_voice_limit = 32;
static float g_music_gain = 1.0f;
static float g_gameplay_gain = 1.0f;
struct TrackGain { float volume; bool uiSound; };
static std::unordered_map<MIX_Track*, TrackGain> g_track_gains;
static void mix_set_gain(MIX_Track* track, float volume, bool uiSound = false) {
    g_track_gains[track] = {volume, uiSound};
    (void)MIX_SetTrackGain(track, volume * (uiSound ? 1.0f : g_gameplay_gain));
}
static void mix_gameplay_gain(float gain) {
    g_gameplay_gain = gain;
    for (const auto& entry : g_track_gains)
        (void)MIX_SetTrackGain(entry.first, entry.second.volume * (entry.second.uiSound ? 1.0f : gain));
}
static std::unordered_map<MIX_Track*, SDL_IOStream*> g_mix_streams;

static void mix_release_stream(MIX_Track* track) {
    auto found=g_mix_streams.find(track);
    if(found==g_mix_streams.end())return;
    (void)MIX_SetTrackIOStream(track,nullptr,false);
    SDL_CloseIO(found->second);
    g_mix_streams.erase(found);
}
static bool mix_stream_file(MIX_Track* track,const std::string& path) {
    SDL_IOStream* io=SDL_IOFromFile(path.c_str(),"rb");
    if(!io)return false;
    if(!MIX_SetTrackIOStream(track,io,false)){SDL_CloseIO(io);return false;}
    // Replacing the input destroys the previous decoder before its file closes.
    auto old=g_mix_streams.find(track);
    if(old!=g_mix_streams.end())SDL_CloseIO(old->second);
    g_mix_streams[track]=io;
    return true;
}
static void mix_collect_streams() {
    for(auto it=g_mix_streams.begin();it!=g_mix_streams.end();) {
        MIX_Track* track=it->first;++it;
        if(!MIX_TrackPlaying(track))mix_release_stream(track);
    }
}

#ifndef MIX_INIT_MP3
#define MIX_INIT_MP3 0x00000008
#endif
#ifndef MIX_DEFAULT_FORMAT
#define MIX_DEFAULT_FORMAT SDL_AUDIO_S16
#endif

static MIX_Track* mix_track_at(int idx) {
    if (idx < 0) return nullptr;
    if ((int)g_mix_channels.size() <= idx) g_mix_channels.resize(idx + 1, nullptr);
    if (!g_mix_channels[idx] && g_mix_mixer) g_mix_channels[idx] = MIX_CreateTrack(g_mix_mixer);
    return g_mix_channels[idx];
}

static int mix_find_channel() {
    for (int i = 0; i < (int)g_mix_channels.size(); ++i) {
        if (!g_mix_channels[i] || !MIX_TrackPlaying(g_mix_channels[i])) return i;
    }
    if (g_mix_channels.size() >= static_cast<size_t>(g_mix_voice_limit)) return -1;
    g_mix_channels.push_back(nullptr);
    return (int)g_mix_channels.size() - 1;
}

static int Mix_InitCompat(int flags) {
    const bool ok = MIX_Init();
    g_mix_initialized = ok;
    return ok ? flags : 0;
}

static int Mix_OpenAudioCompat(int frequency, SDL_AudioFormat format, int channels, int chunksize) {
    // SDL may negotiate a different hardware buffer for the selected device.
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(chunksize).c_str());
    if (g_mix_mixer) return 0;
    // Guard against calling without an initialised audio subsystem: on Android
    // this can crash inside the aaudio backend rather than returning an error.
    if (!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO)) return -1;
    SDL_AudioSpec want{};
    want.freq = frequency;
    want.format = format;
    want.channels = (Uint8)((channels <= 0) ? 2 : channels);
#if defined(__ANDROID__)
    // On Android, SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK can crash when the audio
    // device list hasn't settled yet.  Enumerate and use an explicit device.
    SDL_AudioDeviceID devid = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    int devCount = 0;
    SDL_AudioDeviceID* devs = SDL_GetAudioPlaybackDevices(&devCount);
    if (devs && devCount > 0) {
        devid = devs[0];
    } else {
        devCount = 0;
    }
    SDL_free(devs);
    if (devCount <= 0) {
        SDL_Log("Mix_OpenAudioCompat: no audio playback devices available");
        return -1;
    }
    g_mix_mixer = MIX_CreateMixerDevice(devid, &want);
#else
    g_mix_mixer = MIX_CreateMixerDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want);
#endif
    return g_mix_mixer ? 0 : -1;
}

static const char* Mix_GetErrorCompat() { return SDL_GetError(); }

static std::string availableAudioDecoders() {
    std::ostringstream out;
    const int count = MIX_GetNumAudioDecoders();
    bool first = true;
    for (int i = 0; i < count; ++i) {
        const char* decoder = MIX_GetAudioDecoder(i);
        if (!decoder || !*decoder) continue;
        if (!first) out << ", ";
        out << decoder;
        first = false;
    }
    return out.str();
}

// Retain only a filename. Each playback opens an independent seekable stream;
// neither encoded files nor decoded PCM are cached in their entirety.
static Mix_Chunk* Mix_LoadWAVCompat(const char* path) {
    if(!g_mix_mixer || !path)return nullptr;
    SDL_IOStream* file=SDL_IOFromFile(path,"rb");
    if(!file)return nullptr;
    SDL_CloseIO(file);
    return new Mix_Chunk{path,1.0f};
}
static Mix_Music* Mix_LoadMUSCompat(const char* path) { return Mix_LoadWAVCompat(path); }

static int Mix_PlayChannelCompat(int channel, Mix_Chunk* chunk, int loops) {
    if (!g_mix_mixer || !chunk || chunk->path.empty()) return -1;
    const int idx = (channel < 0) ? mix_find_channel() : channel;
    MIX_Track* t = mix_track_at(idx);
    if (!t) return -1;
    if (!mix_stream_file(t,chunk->path)) {
        SDL_Log("Could not stream SFX '%s': %s",chunk->path.c_str(),SDL_GetError());return -1;
    }
    mix_set_gain(t,chunk->gain,chunk->uiSound);
    const SDL_PropertiesID props = SDL_CreateProperties();
    if (!props) return -1;
    SDL_SetNumberProperty(props, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
    const bool ok = MIX_PlayTrack(t, props);
    SDL_DestroyProperties(props);
    if (!ok) return -1;
    return idx;
}

static int Mix_PlayMusicCompat(Mix_Music* music, int loops) {
    if (!g_mix_mixer || !music || music->path.empty()) return -1;
    if (!g_mix_music_track) g_mix_music_track = MIX_CreateTrack(g_mix_mixer);
    if (!g_mix_music_track) return -1;
    if (!mix_stream_file(g_mix_music_track,music->path)) {
        SDL_Log("Could not stream music '%s': %s",music->path.c_str(),SDL_GetError());return -1;
    }
    mix_set_gain(g_mix_music_track,g_music_gain);
    const SDL_PropertiesID props = SDL_CreateProperties();
    if (!props) return -1;
    SDL_SetNumberProperty(props, MIX_PROP_PLAY_LOOPS_NUMBER, loops);
    const bool ok = MIX_PlayTrack(g_mix_music_track, props);
    SDL_DestroyProperties(props);
    return ok ? 0 : -1;
}

static int Mix_PlayingCompat(int channel) {
    if (channel < 0) {
        for (MIX_Track* t : g_mix_channels) if (t && MIX_TrackPlaying(t)) return 1;
        return 0;
    }
    MIX_Track* t = mix_track_at(channel);
    return (t && MIX_TrackPlaying(t)) ? 1 : 0;
}

static int Mix_PlayingMusicCompat() {
    return (g_mix_music_track && MIX_TrackPlaying(g_mix_music_track)) ? 1 : 0;
}

static void Mix_HaltMusicCompat() {
    if (g_mix_music_track) { (void)MIX_StopTrack(g_mix_music_track, 0); mix_release_stream(g_mix_music_track); }
}

static int Mix_HaltChannelCompat(int channel) {
    if (!g_mix_mixer) return 0;
    if (channel < 0) {
        const bool stopped=MIX_StopAllTracks(g_mix_mixer,0);
        for(MIX_Track* track:g_mix_channels)if(track)mix_release_stream(track);
        if(g_mix_music_track)mix_release_stream(g_mix_music_track);
        return stopped?0:-1;
    }
    MIX_Track* t = mix_track_at(channel);
    if (!t) return 0;
    const bool stopped=MIX_StopTrack(t,0);mix_release_stream(t);return stopped?0:-1;
}

static int Mix_VolumeMusicCompat(int volume) {
    if (!g_mix_mixer) return volume;
    const float gain = std::clamp(volume / 128.0f, 0.0f, 1.0f);
    g_music_gain=gain;
    if (g_mix_music_track) mix_set_gain(g_mix_music_track, gain);
    return volume;
}

static int Mix_VolumeCompat(int channel, int volume) {
    const float gain = std::clamp(volume / 128.0f, 0.0f, 1.0f);
    if (channel < 0) {
        for (MIX_Track* t : g_mix_channels) if (t) mix_set_gain(t, gain, g_track_gains[t].uiSound);
        return volume;
    }
    MIX_Track* t = mix_track_at(channel);
    if (t) mix_set_gain(t, gain, g_track_gains[t].uiSound);
    return volume;
}

static int Mix_VolumeChunkCompat(Mix_Chunk* chunk, int volume) {
    if(chunk)chunk->gain=std::clamp(volume/128.0f,0.0f,1.0f);
    return volume;
}

static void Mix_FreeChunkCompat(Mix_Chunk* chunk) {
    if (!chunk) return;
    delete chunk;
}

static void Mix_FreeMusicCompat(Mix_Music* music) { Mix_FreeChunkCompat(music); }

static void Mix_CloseAudioCompat() {
    if (g_mix_mixer) (void)MIX_StopAllTracks(g_mix_mixer, 0);
    if (g_mix_music_track) {
        mix_release_stream(g_mix_music_track);
        MIX_DestroyTrack(g_mix_music_track);
        g_mix_music_track = nullptr;
    }
    for (MIX_Track*& t : g_mix_channels) {
        if (t) {
            mix_release_stream(t);
            MIX_DestroyTrack(t);
            t = nullptr;
        }
    }
    g_mix_channels.clear();
    g_track_gains.clear();
    if (g_mix_mixer) {
        MIX_DestroyMixer(g_mix_mixer);
        g_mix_mixer = nullptr;
    }
}

static void Mix_QuitCompat() {
    MIX_Quit();
    g_mix_initialized = false;
}

static int musicLoopCount(bool loopingEnabled) {
    return loopingEnabled ? -1 : 0;
}

static bool startMusicWithRetry(Mix_Music* music, int loops) {
    if (!music) return false;
    if (Mix_PlayMusicCompat(music, loops) == 0) return true;
    // Recover from stale music track state by halting and retrying once.
    Mix_HaltMusicCompat();
    return Mix_PlayMusicCompat(music, loops) == 0;
}

static bool audioDriverAvailable(const char* driver) {
    if (!driver || !*driver) return false;
    const int n = SDL_GetNumAudioDrivers();
    for (int i = 0; i < n; ++i) {
        const char* d = SDL_GetAudioDriver(i);
        if (d && std::strcmp(d, driver) == 0) return true;
    }
    return false;
}

static bool setAudioDriverEnv(const char* driver) {
    if (!driver || !*driver) return false;
#if defined(_WIN32)
    const errno_t a = _putenv_s("SDL_AUDIO_DRIVER", driver);
    const errno_t b = _putenv_s("SDL_AUDIODRIVER", driver);
    return a == 0 && b == 0;
#else
    return setenv("SDL_AUDIO_DRIVER", driver, 1) == 0 &&
           setenv("SDL_AUDIODRIVER", driver, 1) == 0;
#endif
}

static bool reinitAudioSubsystemWithDriver(const char* driver) {
    if (!driver || !*driver) return false;
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, driver);
    if (!setAudioDriverEnv(driver)) {
        SDL_Log("Audio mixer retry: could not set audio driver env to %s", driver);
        return false;
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        SDL_Log("Audio mixer retry: SDL_InitSubSystem failed for driver %s: %s", driver, SDL_GetError());
        return false;
    }
    return true;
}
} // namespace
#endif

struct AudioSystem::Impl {
    bool ready = false;
    bool loopingEnabled = true;
    bool shuttingDown = false;
    bool usingJavaBackend = false;
    bool globalAssetsStarted = false;

#if AUDIO_HAS_SDL3_MIXER
    struct PreparedSounds {
        std::array<Mix_Chunk*, 11> chunks{};
        PreparedSounds() = default;
        PreparedSounds(const PreparedSounds&) = delete;
        PreparedSounds(PreparedSounds&& other) noexcept : chunks(other.chunks) { other.chunks = {}; }
        PreparedSounds& operator=(PreparedSounds&& other) noexcept {
            if (this != &other) {
                for (auto* chunk : chunks) if (chunk) Mix_FreeChunkCompat(chunk);
                chunks = other.chunks;
                other.chunks = {};
            }
            return *this;
        }
        ~PreparedSounds() { for (auto* chunk : chunks) if (chunk) Mix_FreeChunkCompat(chunk); }
    };
    std::future<PreparedSounds> pendingSounds;
    bool gameplaySoundsLoaded = false;
    int sfxVolume = 128;
    std::array<Mix_Chunk*, 6> eventSfx{};
    Mix_Chunk* coinSfx = nullptr;
    Mix_Chunk* loseSfx = nullptr;
    Mix_Chunk* victorySfx = nullptr;
    Mix_Chunk* messageSfx = nullptr;
    Mix_Chunk* bumperSfx = nullptr;
    Mix_Music* menuMusic = nullptr;
    Mix_Music* levelMusic = nullptr;
    bool menuMusicPlaying = false;
#endif
};

AudioSystem::~AudioSystem() { shutdown(); }

bool AudioSystem::initialize(bool allowDriverFallback) {
    eventAudio = this;
    if (!impl_) impl_ = new Impl();
    if (impl_->shuttingDown) return false;
    if (impl_->ready) return true;

#if defined(__ANDROID__)
    impl_->usingJavaBackend = AndroidAudioBridge::initialize(quality_.voices);
    impl_->ready = impl_->usingJavaBackend;
    applyOutputGain();
    return impl_->ready;
#endif

#if AUDIO_HAS_SDL3_MIXER
    g_mix_voice_limit = quality_.voices;
    const auto openMixer = [&] {
        return Mix_OpenAudioCompat(quality_.rate, quality_.depth == 32 ? SDL_AUDIO_F32 : SDL_AUDIO_S16,
                                   quality_.channels, quality_.buffer) == 0;
    };
    constexpr int mixerFlags = MIX_INIT_MP3;
    impl_->ready = (Mix_InitCompat(mixerFlags) & mixerFlags) == mixerFlags;
    if (impl_->ready) {
        impl_->ready = openMixer();
    }
    if (!impl_->ready && allowDriverFallback) {
        const char* activeDriver = SDL_GetCurrentAudioDriver();
        const std::string firstError = Mix_GetErrorCompat() ? Mix_GetErrorCompat() : "";
        const bool pipewireHotplugFailed =
            firstError.find("Pipewire: Failed to connect hotplug detection context") != std::string::npos;
        SDL_Log("Audio mixer init failed (driver=%s): %s",
                activeDriver ? activeDriver : "<none>",
                firstError.c_str());

        const char* retryDrivers[] = {
#if defined(__ANDROID__)
            "aaudio", "openslES", "dummy"
#elif PLATFORMER_IOS
            "coreaudio", "dummy"
#elif defined(_WIN32)
            "wasapi", "directsound", "xaudio2", "dummy"
#else
            "pipewire", "pulseaudio", "alsa", "sndio", "dummy"
#endif
        };
        for (const char* driver : retryDrivers) {
            if (pipewireHotplugFailed && std::strcmp(driver, "pipewire") == 0) continue;
            if (!audioDriverAvailable(driver)) continue;
            if (activeDriver && std::strcmp(activeDriver, driver) == 0) continue;
#if defined(__ANDROID__)
            // On Android, rapid SDL_QuitSubSystem/SDL_InitSubSystem cycling can
            // crash the aaudio backend.  Only reinitialise when the subsystem is
            // not currently active (i.e. a previous init attempt already quit it).
            if (SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) {
                SDL_Log("Audio mixer retry skipped on Android (subsystem busy, driver=%s)", driver);
                continue;
            }
#endif
            if (!reinitAudioSubsystemWithDriver(driver)) continue;
            const char* switchedDriver = SDL_GetCurrentAudioDriver();
            if (!switchedDriver || std::strcmp(switchedDriver, driver) != 0) {
                SDL_Log("Audio mixer retry skipped (requested=%s active=%s)",
                        driver,
                        switchedDriver ? switchedDriver : "<none>");
                continue;
            }
            if (openMixer()) {
                impl_->ready = true;
                SDL_Log("Audio mixer init recovered with SDL_AUDIODRIVER=%s", driver);
                break;
            }
            SDL_Log("Audio mixer retry failed (driver=%s): %s", driver, Mix_GetErrorCompat());
        }
    }
#else
    SDL_Log("SDL_mixer not found at compile time: music playback disabled.");
    impl_->ready = false;
#endif

    setLoading(loading_);
    applyBackgroundAudioPolicy();
    return impl_->ready;
}

std::string AudioSystem::qualityOutputDescription() const {
    if (!isReady()) return "Audio unavailable";
#if defined(__ANDROID__)
    return "System-managed output";
#elif AUDIO_HAS_SDL3_MIXER
    SDL_AudioSpec actual{};
    if (g_mix_mixer && MIX_GetMixerFormat(g_mix_mixer, &actual)) {
        return std::to_string(actual.freq) + " Hz, " +
            std::to_string(SDL_AUDIO_BITSIZE(actual.format)) + "-bit" +
            (SDL_AUDIO_ISFLOAT(actual.format) ? " float, " : ", ") +
            std::to_string(actual.channels) + " ch";
    }
#endif
    return "Output format unavailable";
}

AudioQuality::ReloadResult AudioSystem::reloadQuality(AudioQuality::Settings requested) {
    requested = AudioQuality::validated(requested);
    const auto previous = quality_;
    if (requested == previous && isReady()) return AudioQuality::ReloadResult::Applied;
    const bool looping = isLoopingEnabled();
    const bool globalAssets = !isReady() || (impl_ && impl_->globalAssetsStarted);
    const bool menuRequested = menuMusicRequested_;
    const bool halted = musicHalted_;
    const std::string levelPath = levelMusicPath_;
    // Reopen only the active driver; never silently fall back to a dummy device
    // or change the user's driver just to accept an unsupported quality setting.
    const auto reopen = [&](AudioQuality::Settings settings) {
        shutdown(); // Joins the asset worker and releases tracks/streams first.
        quality_ = settings;
        if (!initialize(false)) return false;
        setLoopingEnabled(looping);
        applyVolumes(muted_, musicVolume_, sfxVolume_);
        applyMenuMusicToggle(false);
        if (globalAssets) {
            loadGlobalAssets();
            finishGameplayAssetLoading();
        }
        if (!levelPath.empty()) {
            loadLevelMusic(levelPath);
            menuMusicRequested_ = menuRequested;
        } else {
            applyMenuMusicToggle(menuRequested && !halted);
            menuMusicRequested_ = menuRequested;
        }
        if (halted) haltMusic();
        applyOutputGain();
        if (sleeping_) setSleeping(true);
        return true;
    };
    if (reopen(requested)) return AudioQuality::ReloadResult::Applied;
    SDL_Log("Audio quality reload failed; restoring previous settings: %s", SDL_GetError());
    if (reopen(previous)) return AudioQuality::ReloadResult::Restored;
    shutdown();
    quality_ = previous;
    levelMusicPath_ = levelPath;
    menuMusicRequested_ = menuRequested;
    musicHalted_ = halted;
    SDL_Log("Audio quality rollback failed; audio unavailable");
    return AudioQuality::ReloadResult::Unavailable;
}

void AudioSystem::shutdown() {
    if (eventAudio == this) { eventAudio = nullptr; SoundEvents::take(); }
    levelMusicPath_.clear();
    if (!impl_) return;
    if (impl_->shuttingDown) return;
#if PLATFORMER_IOS
    if (impl_->ready && appliedBackgroundAudioMode_ &&
        *appliedBackgroundAudioMode_ != IosBackgroundAudio::Mode::Mix)
        IosBackgroundAudio::apply(IosBackgroundAudio::Mode::Mix);
    appliedBackgroundAudioMode_.reset();
#endif
    impl_->shuttingDown = true;

#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::shutdown();
        delete impl_;
        impl_ = nullptr;
        return;
    }
#endif

    if (impl_->ready) {
        haltMusic();
        haltAllChannels();
    }
    unloadLevelMusic();
    unloadGlobalAssets();

#if AUDIO_HAS_SDL3_MIXER
    // Handle partial init safely (e.g. Mix_Init succeeded but open device failed).
    if (g_mix_mixer) {
        Mix_CloseAudioCompat();
    }
    if (g_mix_initialized) {
        Mix_QuitCompat();
    }
#endif

    delete impl_;
    impl_ = nullptr;
}

void AudioSystem::applyOutputGain() {
    const float gain = (loading_ || sleeping_) ? 0.0f : 1.0f;
#if defined(__ANDROID__)
    if (impl_ && impl_->usingJavaBackend) {
        AndroidAudioBridge::applyVolumes(muted_ || gain == 0.0f, musicVolume_, sfxVolume_, pauseGain_);
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (g_mix_mixer) {
        (void)MIX_SetMixerGain(g_mix_mixer, gain);
        mix_gameplay_gain(pauseGain_);
    }
#endif
}

void AudioSystem::updateGameplayPause(bool paused, float elapsedSeconds) {
    // Reverse from the current gain so rapid pause toggles never jump in volume.
    if (!(elapsedSeconds > 0.0f)) return;
    const float step = std::min(elapsedSeconds, 0.2f) / 0.2f;
    const float next = paused ? std::max(0.0f, pauseGain_ - step)
                              : std::min(1.0f, pauseGain_ + step);
    if (next == pauseGain_) return;
    pauseGain_ = next;
    applyOutputGain();
}

void AudioSystem::resetGameplayPause() {
    pauseGain_ = 1.0f;
    applyOutputGain();
}

void AudioSystem::applyBackgroundAudioPolicy() {
#if PLATFORMER_IOS
    if (!isReady() || impl_->shuttingDown) return;
    const auto desired = IosBackgroundAudio::effective(backgroundAudioMode_, loading_, sleeping_,
                                                        muted_, musicVolume_, sfxVolume_);
    if (appliedBackgroundAudioMode_ == desired) return;
    if (IosBackgroundAudio::apply(desired)) appliedBackgroundAudioMode_ = desired;
#endif
}

void AudioSystem::setBackgroundAudioMode(IosBackgroundAudio::Mode mode) {
    backgroundAudioMode_ = mode;
    applyBackgroundAudioPolicy();
}

void AudioSystem::setLoading(bool loading) {
    const bool changed = loading_ != loading;
    loading_ = loading;
    applyOutputGain();
    if (changed) applyBackgroundAudioPolicy();
}

void AudioSystem::setSleeping(bool sleeping) {
    sleeping_ = sleeping;
#if PLATFORMER_IOS
    // SDL can restore its audio session during a foreground transition.
    appliedBackgroundAudioMode_.reset();
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (g_mix_mixer) {
        if (sleeping) (void)MIX_PauseAllTracks(g_mix_mixer);
        else (void)MIX_ResumeAllTracks(g_mix_mixer);
    }
#endif
    applyOutputGain();
    applyBackgroundAudioPolicy();
}

bool AudioSystem::isReady() const { return impl_ && impl_->ready; }

void AudioSystem::setLoopingEnabled(bool enabled) {
    if (!impl_) impl_ = new Impl();
    impl_->loopingEnabled = enabled;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::setLoopingEnabled(enabled);
    }
#endif
}

bool AudioSystem::isLoopingEnabled() const {
    return impl_ ? impl_->loopingEnabled : true;
}

void AudioSystem::loadGlobalAssets() {
    if (!isReady() || impl_->shuttingDown) return;
    if (impl_->globalAssetsStarted) return;
    impl_->globalAssetsStarted = true;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::loadGlobalAssets();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    const std::string decoders = availableAudioDecoders();
    if (!impl_->pendingSounds.valid() && !impl_->gameplaySoundsLoaded) {
        std::array<std::string, 11> paths{{ResolveAssetPath("assets/Audio/sfx/Coin.mp3"),
            ResolveAssetPath("assets/Audio/sfx/Lose.mp3"), ResolveAssetPath("assets/Audio/sfx/Victory.mp3"),
            ResolveAssetPath("assets/Audio/sfx/Message.mp3"), ResolveAssetPath("assets/Audio/sfx/Bumper.mp3"),
            ResolveAssetPath(SoundEvents::paths[0]), ResolveAssetPath(SoundEvents::paths[1]),
            ResolveAssetPath(SoundEvents::paths[2]), ResolveAssetPath(SoundEvents::paths[3]),
            ResolveAssetPath(SoundEvents::paths[4]), ResolveAssetPath(SoundEvents::paths[5])}};
        auto prepare = [paths] {
            Impl::PreparedSounds sounds;
            for (size_t i = 0; i < paths.size(); ++i) {
                sounds.chunks[i] = Mix_LoadWAVCompat(paths[i].c_str());
                if (sounds.chunks[i] && i >= 8) sounds.chunks[i]->uiSound = true;
                if (!sounds.chunks[i]) SDL_Log("Could not load sfx '%s': %s", paths[i].c_str(), SDL_GetError());
            }
            return sounds;
        };
        try { impl_->pendingSounds = std::async(std::launch::async, prepare); }
        catch (const std::exception&) { impl_->pendingSounds = std::async(std::launch::deferred, prepare); }
    }

    if (!impl_->menuMusic) {
        impl_->menuMusic = Mix_LoadMUSCompat(ResolveAssetPath("assets/Audio/Music/menu.mp3").c_str());
        if (!impl_->menuMusic) {
            impl_->menuMusic = Mix_LoadMUSCompat(ResolveAssetPath("assets/Audio/Music/Menu.mp3").c_str());
        }
        if (!impl_->menuMusic) {
            SDL_Log("Could not load menu music: %s", Mix_GetErrorCompat());
            if (!decoders.empty()) SDL_Log("Available audio decoders: %s", decoders.c_str());
        }
    }
#endif
}

bool AudioSystem::gameplayAssetsReady() const {
#if AUDIO_HAS_SDL3_MIXER
    if (impl_ && impl_->pendingSounds.valid()) {
        const auto state = impl_->pendingSounds.wait_for(std::chrono::seconds(0));
        return state == std::future_status::ready || state == std::future_status::deferred;
    }
#endif
    return true;
}

void AudioSystem::finishGameplayAssetLoading() {
#if AUDIO_HAS_SDL3_MIXER
    if (!impl_ || !impl_->pendingSounds.valid()) return;
    try {
        auto sounds = impl_->pendingSounds.get();
        impl_->coinSfx = sounds.chunks[0]; impl_->loseSfx = sounds.chunks[1];
        impl_->victorySfx = sounds.chunks[2]; impl_->messageSfx = sounds.chunks[3]; impl_->bumperSfx = sounds.chunks[4];
        std::copy_n(sounds.chunks.begin()+5, 6, impl_->eventSfx.begin());
        for (auto* chunk : sounds.chunks) if (chunk) Mix_VolumeChunkCompat(chunk, impl_->sfxVolume);
        sounds.chunks = {};
        impl_->gameplaySoundsLoaded = true;
    } catch (const std::exception& error) { SDL_Log("SFX asset preparation failed: %s", error.what()); }
#endif
}

void AudioSystem::unloadGlobalAssets() {
    if (!impl_) return;
    finishGameplayAssetLoading(); // Join the worker before freeing audio or destroying its mixer.
    impl_->globalAssetsStarted = false;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::unloadGlobalAssets();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    impl_->gameplaySoundsLoaded = false;
    if (!g_mix_mixer) {
        impl_->eventSfx = {};
        impl_->coinSfx = nullptr;
        impl_->loseSfx = nullptr;
        impl_->victorySfx = nullptr;
        impl_->messageSfx = nullptr;
        impl_->bumperSfx = nullptr;
        impl_->menuMusic = nullptr;
        impl_->menuMusicPlaying = false;
        return;
    }
    // Stop any active playback before freeing underlying audio buffers.
    Mix_HaltMusicCompat();
    Mix_HaltChannelCompat(-1);
    for (auto*& chunk : impl_->eventSfx) { if (chunk) Mix_FreeChunkCompat(chunk); chunk = nullptr; }
    if (impl_->coinSfx) { Mix_FreeChunkCompat(impl_->coinSfx); impl_->coinSfx = nullptr; }
    if (impl_->loseSfx) { Mix_FreeChunkCompat(impl_->loseSfx); impl_->loseSfx = nullptr; }
    if (impl_->victorySfx) { Mix_FreeChunkCompat(impl_->victorySfx); impl_->victorySfx = nullptr; }
    if (impl_->messageSfx) { Mix_FreeChunkCompat(impl_->messageSfx); impl_->messageSfx = nullptr; }
    if (impl_->bumperSfx) { Mix_FreeChunkCompat(impl_->bumperSfx); impl_->bumperSfx = nullptr; }
    if (impl_->menuMusic) { Mix_FreeMusicCompat(impl_->menuMusic); impl_->menuMusic = nullptr; }
    impl_->menuMusicPlaying = false;
#endif
}

void AudioSystem::applyVolumes(bool muteAllAudio, int musicVolume, int sfxVolume) {
    muted_ = muteAllAudio; musicVolume_ = musicVolume; sfxVolume_ = sfxVolume;
    applyBackgroundAudioPolicy();
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        applyOutputGain();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    const int appliedMusic = muteAllAudio ? 0 : musicVolume;
    const int appliedSfx = muteAllAudio ? 0 : sfxVolume;
    impl_->sfxVolume = appliedSfx;
    if (gameplayAssetsReady()) finishGameplayAssetLoading();
    Mix_VolumeMusicCompat(appliedMusic);
    Mix_VolumeCompat(-1, appliedSfx);
    for (auto* chunk : impl_->eventSfx) if (chunk) Mix_VolumeChunkCompat(chunk, appliedSfx);
    if (impl_->coinSfx) Mix_VolumeChunkCompat(impl_->coinSfx, appliedSfx);
    if (impl_->loseSfx) Mix_VolumeChunkCompat(impl_->loseSfx, appliedSfx);
    if (impl_->victorySfx) Mix_VolumeChunkCompat(impl_->victorySfx, appliedSfx);
    if (impl_->messageSfx) Mix_VolumeChunkCompat(impl_->messageSfx, appliedSfx);
    if (impl_->bumperSfx) Mix_VolumeChunkCompat(impl_->bumperSfx, appliedSfx);
#endif
}

void AudioSystem::setEditorActive(bool active) {
    if (!eventAudio) return;
    eventAudio->editorActive_ = active;
    eventAudio->applyMenuMusicToggle(eventAudio->menuMusicRequested_);
}

void AudioSystem::applyMenuMusicToggle(bool menuMusicEnabled) {
    menuMusicRequested_ = menuMusicEnabled;
    if (menuMusicEnabled) musicHalted_ = false;
    menuMusicEnabled = menuMusicEnabled && !editorActive_;
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::applyMenuMusicToggle(menuMusicEnabled);
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (menuMusicEnabled && impl_->menuMusic) {
        if (!impl_->menuMusicPlaying || !Mix_PlayingMusicCompat()) {
            impl_->menuMusicPlaying = startMusicWithRetry(impl_->menuMusic, musicLoopCount(impl_->loopingEnabled));
        }
    } else if (impl_->menuMusicPlaying) {
        Mix_HaltMusicCompat();
        impl_->menuMusicPlaying = false;
    }
#endif
}

void AudioSystem::loadLevelMusic(const std::string& musicPath) {
    musicHalted_ = false;
    levelMusicPath_ = musicPath;
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::loadLevelMusic(musicPath);
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    unloadLevelMusic();
    levelMusicPath_ = musicPath;
    if (musicPath.empty()) return;
    impl_->levelMusic = Mix_LoadMUSCompat(ResolveAssetPath(musicPath).c_str());
    if (impl_->levelMusic) {
        impl_->menuMusicPlaying = false;
        (void)startMusicWithRetry(impl_->levelMusic, musicLoopCount(impl_->loopingEnabled));
    } else {
        SDL_Log("Could not load music: %s (%s)", musicPath.c_str(), Mix_GetErrorCompat());
        const std::string decoders = availableAudioDecoders();
        if (!decoders.empty()) SDL_Log("Available audio decoders: %s", decoders.c_str());
    }
#else
    (void)musicPath;
#endif
}

void AudioSystem::unloadLevelMusic() {
    levelMusicPath_.clear();
    if (!impl_) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::unloadLevelMusic();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (!g_mix_mixer) {
        impl_->levelMusic = nullptr;
        return;
    }
    if (impl_->levelMusic) {
        Mix_HaltMusicCompat();
        Mix_FreeMusicCompat(impl_->levelMusic);
        impl_->levelMusic = nullptr;
    }
#endif
}

void AudioSystem::ensureLevelMusic(bool paused, bool deathSequenceActive, bool levelCompleteActive) {
    if (gameplayAssetsReady()) finishGameplayAssetLoading();
    if (!isReady() || impl_->shuttingDown) return;
    if (!paused && !deathSequenceActive && !levelCompleteActive) musicHalted_ = false;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::ensureLevelMusic(paused, deathSequenceActive, levelCompleteActive);
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (impl_->levelMusic &&
        !paused &&
        !deathSequenceActive &&
        !levelCompleteActive &&
        !Mix_PlayingMusicCompat()) {
        (void)startMusicWithRetry(impl_->levelMusic, musicLoopCount(impl_->loopingEnabled));
    }
#else
    (void)paused;
    (void)deathSequenceActive;
    (void)levelCompleteActive;
#endif
}

void AudioSystem::haltMusic() {
    musicHalted_ = true;
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::haltMusic();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    Mix_HaltMusicCompat();
#endif
}

void AudioSystem::haltAllChannels() {
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::haltAllChannels();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    Mix_HaltChannelCompat(-1);
#endif
}

void AudioSystem::playCoinSfx() {
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::playCoinSfx();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (impl_->coinSfx) Mix_PlayChannelCompat(-1, impl_->coinSfx, 0);
#endif
}

void AudioSystem::playLoseSfx() {
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::playLoseSfx();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (impl_->loseSfx) Mix_PlayChannelCompat(-1, impl_->loseSfx, 0);
#endif
}

void AudioSystem::playBumperSfx() {
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::playBumperSfx();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (impl_->bumperSfx) Mix_PlayChannelCompat(-1, impl_->bumperSfx, 0);
#endif
}

void AudioSystem::playMessageSfx() {
    if (!isReady() || impl_->shuttingDown) return;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        AndroidAudioBridge::playMessageSfx();
        return;
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (impl_->messageSfx) Mix_PlayChannelCompat(-1, impl_->messageSfx, 0);
#endif
}

int AudioSystem::playVictorySfx() {
    if (!isReady() || impl_->shuttingDown) return -1;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        return AndroidAudioBridge::playVictorySfx();
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    if (impl_->victorySfx) return Mix_PlayChannelCompat(-1, impl_->victorySfx, 0);
#endif
    return -1;
}

bool AudioSystem::isChannelPlaying(int channel) const {
    if (!isReady() || impl_->shuttingDown) return false;
#if defined(__ANDROID__)
    if (impl_->usingJavaBackend) {
        return AndroidAudioBridge::isChannelPlaying(channel);
    }
#endif
#if AUDIO_HAS_SDL3_MIXER
    return Mix_PlayingCompat(channel) != 0;
#else
    (void)channel;
    return false;
#endif
}


void AudioSystem::pumpEventSfx() {
    if (!SDL_IsMainThread() || !eventAudio || !eventAudio->isReady()) return;
    auto* audio = eventAudio;
#if AUDIO_HAS_SDL3_MIXER
    mix_collect_streams();
#endif
    if (!audio->gameplayAssetsReady()) return;
    audio->finishGameplayAssetLoading();
    const unsigned events = SoundEvents::take();

    for (unsigned i=0; i<SoundEvents::paths.size(); ++i) {
        if (!(events & (1u<<i))) continue;

#if defined(__ANDROID__)
        if (audio->impl_->usingJavaBackend) { AndroidAudioBridge::playEventSfx(static_cast<int>(i)); continue; }
#endif
#if AUDIO_HAS_SDL3_MIXER
        if (audio->impl_->eventSfx[i]) Mix_PlayChannelCompat(-1, audio->impl_->eventSfx[i], 0);
#endif
    }
}
