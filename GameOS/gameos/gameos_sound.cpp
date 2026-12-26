#include "gameos.hpp"
#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>
#include <stddef.h>
#include <stdint.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "utils/vec.h"
#include "utils/audio_resampler.h"
#include "utils/jobs.h"

// How it fits together: SDL_mixer owns the output device and mixes the sounds which are kept in memory
// (effects, radio, Betty). Everything that is produced while it plays - music and speech files read from
// disk, the sound of movies - is mixed by mix_streams(), which SDL_mixer calls for its music slot.
// All of them share the gosAudio channels and the same volume and panning rules.

// SDL_mixer volumes go from 0 to MIX_MAX_VOLUME (128)
static const int MAX_VOLUME = MIX_MAX_VOLUME;
// every sound is played at this part of its recorded level, which leaves headroom for many at once
static const int CHUNK_VOLUME = 50;
// how much of a streamed file is read at once, about 0.1 s of 22 kHz 16 bit stereo
// (a multiple of every frame size, which is 1, 2 or 4 bytes)
static const uint32_t STREAM_BLOCK_SIZE = 8192;

static const SDL_AudioFormat OUTPUT_FORMAT = AUDIO_S16SYS;
static const int OUTPUT_CHANNELS = 2;
static const int OUTPUT_FRAME_SIZE = OUTPUT_CHANNELS * (int)sizeof(int16_t);

////////////////////////////////////////////////////////////////////////////////
// Balance control like DirectSound's: centre plays both sides at full level (so sounds that are not panned
// are untouched), panning to one side only turns the other side down.
static float left_level(float pan) { return pan > 0.0f ? 1.0f - pan : 1.0f; }
static float right_level(float pan) { return pan < 0.0f ? 1.0f + pan : 1.0f; }

// SDL_mixer forgets a channel's panning whenever a sound on it ends, so this is called before every play.
static void applyPanning(int channel, float pan)
{
    Mix_SetPanning(channel, (Uint8)(left_level(pan) * 255.0f + 0.5f), (Uint8)(right_level(pan) * 255.0f + 0.5f));
}

struct StereoGain {
    float left;
    float right;
};

// Adds what the stream has (at most the given number of sample frames) to the output. The level moves from
// one gain to the other on the way: changing it in steps can be heard as crackling during fades.
// Returns the number of frames mixed.
static int mix_stream(AudioResampler& stream, int16_t* out, int frames, StereoGain from, StereoGain to)
{
    float buf[1024 * OUTPUT_CHANNELS];
    int done = 0;
    while(done < frames) {
        const int got = stream.get(buf, std::min(frames - done, 1024));
        if(!got)
            break;
        for(int i = 0; i < got; ++i) {
            const float t = (float)(done + i + 1) / (float)frames;
            const float left = 32768.0f * (from.left + (to.left - from.left) * t);
            const float right = 32768.0f * (from.right + (to.right - from.right) * t);
            int16_t* dst = out + (done + i) * OUTPUT_CHANNELS;
            dst[0] = (int16_t)lrintf(clamp(dst[0] + buf[i * 2] * left, -32768.0f, 32767.0f));
            dst[1] = (int16_t)lrintf(clamp(dst[1] + buf[i * 2 + 1] * right, -32768.0f, 32767.0f));
        }
        done += got;
    }
    return done;
}

////////////////////////////////////////////////////////////////////////////////
// A PCM wave file which is read while it plays. Or the samples of a compressed one (the game's music), which is
// decompressed on another thread: a whole piece at once would stop the game for a moment. It is silent until then
class WaveFileStream {

    public:
        // NULL if the file can't be opened or is not 8/16 bit PCM or Microsoft ADPCM
        static WaveFileStream* open(const char* file_name, int output_rate);
        // samples from SDL_LoadWAV. Takes ownership of them, unless it returns NULL
        static WaveFileStream* fromSamples(Uint8* samples, uint32_t size, const SDL_AudioSpec& spec, int output_rate);
        ~WaveFileStream() {
            jobs::wait(loading_);
            delete converted_;
            if(file_)
                SDL_RWclose(file_);
            SDL_FreeWAV(samples_);
        }

        // false while the file is being decompressed. The rest must not be used until then
        bool isReady() const { return jobs::done(loading_); }

        void rewind();
        // converts enough of the file for this many output frames, unless it ends before that
        void prepare(int frames, bool loop);
        AudioResampler& converted() { return *converted_; }

    private:
        WaveFileStream(): file_(NULL), samples_(NULL), converted_(NULL), format_(0), channels_(0), bits_(0), data_start_(0), data_size_(0), pos_(0), ended_(false) {}
        bool parseHeader(int output_rate);
        bool setSamples(Uint8* samples, uint32_t size, const SDL_AudioSpec& spec, int output_rate);
        void decompress(const char* file_name, int output_rate);

        SDL_RWops* file_;
        Uint8* samples_;    // what file_ reads if they are in memory
        AudioResampler* converted_;
        jobs::Handle loading_;
        int format_;
        int channels_;
        int bits_;
        Sint64 data_start_;
        uint32_t data_size_;
        uint32_t pos_;
        bool ended_;
};

WaveFileStream* WaveFileStream::open(const char* file_name, int output_rate)
{
    SDL_RWops* file = SDL_RWFromFile(file_name, "rb");
    if(!file)
        return NULL;

    WaveFileStream* s = new WaveFileStream();
    s->file_ = file;
    if(s->parseHeader(output_rate))
        return s;

    if(s->format_ == 2 /*Microsoft ADPCM*/ && s->channels_ >= 1 && s->channels_ <= 2) {
        SDL_RWclose(s->file_);
        s->file_ = NULL;
        const std::string name = file_name;
        s->loading_ = jobs::start([s, name, output_rate]() { s->decompress(name.c_str(), output_rate); });
        return s;
    }
    delete s;
    return NULL;
}

WaveFileStream* WaveFileStream::fromSamples(Uint8* samples, uint32_t size, const SDL_AudioSpec& spec, int output_rate)
{
    WaveFileStream* s = new WaveFileStream();
    if(s->setSamples(samples, size, spec, output_rate))
        return s;
    delete s;
    return NULL;
}

bool WaveFileStream::setSamples(Uint8* samples, uint32_t size, const SDL_AudioSpec& spec, int output_rate)
{
    if((spec.format != AUDIO_U8 && spec.format != AUDIO_S16LSB) || spec.channels < 1 || spec.channels > 2 ||
       spec.freq < 1000 || spec.freq > 384000)
        return false;
    const int bits = SDL_AUDIO_BITSIZE(spec.format);
    size -= size % (spec.channels * bits / 8);
    SDL_RWops* file = size && size <= 0x7fffffff ? SDL_RWFromConstMem(samples, (int)size) : NULL;
    if(!file)
        return false;

    file_ = file;
    samples_ = samples;
    channels_ = spec.channels;
    bits_ = bits;
    data_size_ = size;
    converted_ = new AudioResampler(spec.freq, output_rate);
    return true;
}

// on another thread
void WaveFileStream::decompress(const char* file_name, int output_rate)
{
    SDL_AudioSpec spec;
    Uint8* samples = NULL;
    Uint32 size = 0;
    if(SDL_LoadWAV(file_name, &spec, &samples, &size)) {
        if(setSamples(samples, size, spec, output_rate))
            return;
        SDL_FreeWAV(samples);
    }
    ended_ = true; // damaged, there is nothing to play
    converted_ = new AudioResampler(output_rate, output_rate);
    converted_->flush();
}

bool WaveFileStream::parseHeader(int output_rate)
{
    const Sint64 file_size = SDL_RWsize(file_);
    if(file_size <= 0 || SDL_ReadLE32(file_) != 0x46464952 /*RIFF*/)
        return false;
    SDL_ReadLE32(file_); // the size of the whole file, some files have it wrong
    if(SDL_ReadLE32(file_) != 0x45564157 /*WAVE*/)
        return false;

    int rate = 0;
    uint32_t frame_size = 0;
    for(Sint64 chunk = 12; chunk + 8 <= file_size; ) {
        if(SDL_RWseek(file_, chunk, RW_SEEK_SET) < 0)
            return false;
        const uint32_t type = SDL_ReadLE32(file_);
        const uint32_t size = SDL_ReadLE32(file_);

        if(type == 0x20746d66 /*fmt */ && size >= 16) {
            format_ = SDL_ReadLE16(file_);
            channels_ = SDL_ReadLE16(file_);
            rate = (int)SDL_ReadLE32(file_);
            SDL_ReadLE32(file_); // bytes per second
            frame_size = SDL_ReadLE16(file_);
            bits_ = SDL_ReadLE16(file_);
            if(format_ != 1 /*PCM*/ || (bits_ != 8 && bits_ != 16) || channels_ < 1 || channels_ > 2 ||
               rate < 1000 || rate > 384000 || frame_size != (uint32_t)(channels_ * bits_ / 8))
                return false;
        } else if(type == 0x61746164 /*data*/) {
            data_start_ = chunk + 8;
            data_size_ = (uint32_t)std::min((Sint64)size, file_size - data_start_);
            break;
        }
        chunk += 8 + (Sint64)size + (size & 1);
    }

    if(!frame_size || data_size_ < frame_size)
        return false;
    data_size_ -= data_size_ % frame_size;

    converted_ = new AudioResampler(rate, output_rate);
    return true;
}

void WaveFileStream::rewind()
{
    if(!file_)
        return; // damaged
    converted_->clear();
    pos_ = 0;
    ended_ = SDL_RWseek(file_, data_start_, RW_SEEK_SET) < 0;
}

void WaveFileStream::prepare(int frames, bool loop)
{
    int16_t buf[STREAM_BLOCK_SIZE / sizeof(int16_t)];
    while(!ended_ && converted_->available() < frames) {
        const uint32_t wanted = std::min(STREAM_BLOCK_SIZE, data_size_ - pos_);
        const bool ok = SDL_RWread(file_, buf, 1, wanted) == wanted;
        if(ok && bits_ == 8) {
            converted_->put((const uint8_t*)buf, (int)wanted / channels_, channels_);
        } else if(ok) {
            for(uint32_t i = 0; i < wanted / 2; ++i)
                buf[i] = (int16_t)SDL_SwapLE16(buf[i]);
            converted_->put(buf, (int)wanted / 2 / channels_, channels_);
        }
        pos_ += wanted;
        if(ok && pos_ < data_size_)
            continue;

        if(ok && loop && SDL_RWseek(file_, data_start_, RW_SEEK_SET) >= 0) {
            pos_ = 0; // goes on without a gap
        } else {
            ended_ = true;
            converted_->flush();
        }
    }
}

////////////////////////////////////////////////////////////////////////////////
// A sound to be played on a channel: either in memory (in the output format) or a file read as it plays
class gosAudio {

    public:
        // The conversion is done on another thread and returns the samples in the output format, none if it failed
        explicit gosAudio(std::function<std::vector<uint8_t>()> convert): file_(NULL) {
            memset(&mix_chunk_, 0, sizeof(mix_chunk_));
            conversion_ = jobs::start([this, convert]() { samples_ = convert(); });
        }
        explicit gosAudio(WaveFileStream* file): file_(file) {
            memset(&mix_chunk_, 0, sizeof(mix_chunk_));
        }
        ~gosAudio() {
            jobs::wait(conversion_);
            delete file_;
        }

        WaveFileStream* file() { return file_; }
        // waits until the sound is converted, which it nearly always is long before it is played. NULL if that failed
        Mix_Chunk* chunk() {
            if(conversion_) {
                jobs::wait(conversion_);
                conversion_.reset();
                mix_chunk_.abuf = samples_.data();
                mix_chunk_.alen = (Uint32)samples_.size();
                mix_chunk_.volume = CHUNK_VOLUME;
            }
            return mix_chunk_.alen ? &mix_chunk_ : NULL;
        }

    private:
        gosAudio(const gosAudio&);
        gosAudio& operator=(const gosAudio&);

        std::vector<uint8_t> samples_;
        jobs::Handle conversion_;
        WaveFileStream* file_;
        Mix_Chunk mix_chunk_;
};

// Samples which the game delivers while they play (movies)
class gosStreamedAudio {
    public:
        gosStreamedAudio(int bits, int channels, int rate, int output_rate):
            stream_(rate, output_rate), bits_(bits), channels_(channels), volume_(1.0f), mixed_volume_(1.0f) {}

        void put(const void* data, int size) {
            const int frames = size / (bits_ / 8 * channels_);
            switch(bits_) {
                case 8: stream_.put((const uint8_t*)data, frames, channels_); break;
                case 16: stream_.put((const int16_t*)data, frames, channels_); break;
                case 32: stream_.put((const float*)data, frames, channels_); break;
            }
        }

        AudioResampler stream_;
        const int bits_;
        const int channels_;
        float volume_;
        float mixed_volume_;    // where the last output block ended

    private:
        gosStreamedAudio(const gosStreamedAudio&);
        gosStreamedAudio& operator=(const gosStreamedAudio&);
};

////////////////////////////////////////////////////////////////////////////////
class SoundEngine {

    public:
        SoundEngine();
        bool init(int frequency);
        void destroy();

        // without a device the game runs silently and there is no point in loading any sound
        bool isOpen() const { return is_open_; }
        int getFrequency() const { return frequency_; }

        void addAudio(gosAudio* audio) { audioList_.push_back(audio); }
        void deleteAudio(gosAudio* audio);

        void addStreamedAudio(gosStreamedAudio* audio);
        void deleteStreamedAudio(gosStreamedAudio* audio);
        void queueStreamedAudio(gosStreamedAudio* audio, const void* data, int size);
        void setStreamedVolume(gosStreamedAudio* audio, float volume);

        gosAudio_ChannelInfo* getChannel(int i) {
            gosASSERT(i >= 0 && i < NUM_CHANNELS);
            return &channel_info_[i];
        }

        void setVolume(int channel, float volume);
        void setPanning(int channel, float pan);
        void play(int channel, bool loop);
        void pause(int channel, bool paused);
        void stop(int channel);
        gosAudio_PlayMode getPlayMode(int channel);

        static const int NUM_CHANNELS = 32;

    private:
        static void SDLCALL mix_streams(void* udata, Uint8* stream, int len);
        void mixStreams(int16_t* out, int frames);
        StereoGain getGain(int channel) const;

        // a file being played on a channel
        struct FileChannel {
            WaveFileStream* file;
            bool loop;
            bool paused;
            StereoGain gain;    // where the mixer should go
            StereoGain mixed;   // where the last output block ended
        };

        std::vector<gosAudio*> audioList_;
        int frequency_; // Hz
        bool is_started_; // SDL audio
        bool is_open_;    // the device
        gosAudio_ChannelInfo channel_info_[NUM_CHANNELS];
        gosAudio* playing_[NUM_CHANNELS];   // what was started last, the assigned sound may be another by now
        bool paused_[NUM_CHANNELS];

        // Used by the audio thread, guarded by the mutex. SDL_mixer calls the mixer with its own lock held:
        // never call SDL_mixer while holding the mutex.
        std::mutex mutex_;
        FileChannel files_[NUM_CHANNELS];
        std::vector<gosStreamedAudio*> streamedAudioList_;
};

SoundEngine::SoundEngine(): frequency_(0), is_started_(false), is_open_(false)
{
    memset(&channel_info_, 0, sizeof(channel_info_));
    memset(&files_, 0, sizeof(files_));
    for(int i = 0; i < NUM_CHANNELS; ++i) {
        channel_info_[i].ePlayMode = gosAudio_Stop;
        channel_info_[i].fVolume = 1.0f; // SDL_mixer's channels start at full volume
        playing_[i] = NULL;
        paused_[i] = false;
        files_[i].gain = getGain(i);
    }
}

bool SoundEngine::init(int frequency)
{
    // keep going without sound if anything fails
    if(SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
        SPEW(("AUDIO", "Failed to initialize SDL audio: %s. Sound is disabled.\n", SDL_GetError()));
        return false;
    }
    is_started_ = true;

    frequency_ = frequency;
    // the same delay at any rate (about 45 ms), and a power of two
    const int chunksize = frequency_ >= 88200 ? 4096 : frequency_ >= 44100 ? 2048 : 1024;

    // All sounds are converted to the requested format, so the device has to take exactly that (SDL converts
    // if the hardware can't). Mix_OpenAudio would accept whatever rate and number of speakers the system
    // prefers, and every sound would play at the wrong speed.
    if(Mix_OpenAudioDevice(frequency_, OUTPUT_FORMAT, OUTPUT_CHANNELS, chunksize, NULL, 0) == -1) {
        SPEW(("AUDIO", "Failed to open the audio device: %s. Sound is disabled.\n", Mix_GetError()));
        return false;
    }
    is_open_ = true;

    int audio_rate = 0, audio_channels = 0;
    Uint16 audio_format = 0;
    Mix_QuerySpec(&audio_rate, &audio_format, &audio_channels);
    printf("Opened audio at %d Hz %d bit, %d channels, %d frames audio buffer\n", audio_rate,
            SDL_AUDIO_BITSIZE(audio_format), audio_channels, chunksize);
    gosASSERT(audio_rate == frequency_ && audio_format == OUTPUT_FORMAT && audio_channels == OUTPUT_CHANNELS);

    const int num_allocated_chanels = Mix_AllocateChannels(NUM_CHANNELS);
    (void)num_allocated_chanels;
    gosASSERT(NUM_CHANNELS == num_allocated_chanels);

    Mix_HookMusic(mix_streams, this);
    return true;
}

void SoundEngine::destroy()
{
    if(is_open_) {
        Mix_HookMusic(NULL, NULL);
        Mix_HaltChannel(-1);
        Mix_CloseAudio();
        is_open_ = false;
    }

    // the audio thread is gone
    for(size_t i = 0; i < audioList_.size(); ++i)
        delete audioList_[i];
    audioList_.clear();
    for(size_t i = 0; i < streamedAudioList_.size(); ++i)
        delete streamedAudioList_[i];
    streamedAudioList_.clear();

    if(is_started_)
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    is_started_ = false;
}

void SoundEngine::deleteAudio(gosAudio* audio)
{
    for(int i = 0; i < NUM_CHANNELS; ++i) {
        if(playing_[i] == audio)
            stop(i);
        if(channel_info_[i].hAudio == audio)
            channel_info_[i].hAudio = NULL;
    }
    audioList_.erase(std::remove(audioList_.begin(), audioList_.end(), audio), audioList_.end());
    delete audio;
}

void SoundEngine::addStreamedAudio(gosStreamedAudio* audio)
{
    std::lock_guard<std::mutex> lock(mutex_);
    streamedAudioList_.push_back(audio);
}

void SoundEngine::deleteStreamedAudio(gosStreamedAudio* audio)
{
    std::lock_guard<std::mutex> lock(mutex_);
    streamedAudioList_.erase(std::remove(streamedAudioList_.begin(), streamedAudioList_.end(), audio),
            streamedAudioList_.end());
    delete audio;
}

void SoundEngine::queueStreamedAudio(gosStreamedAudio* audio, const void* data, int size)
{
    if(!is_open_) // nobody would take it out again
        return;
    std::lock_guard<std::mutex> lock(mutex_);
    audio->put(data, size);
}

void SoundEngine::setStreamedVolume(gosStreamedAudio* audio, float volume)
{
    std::lock_guard<std::mutex> lock(mutex_);
    audio->volume_ = saturate(volume);
}

StereoGain SoundEngine::getGain(int channel) const
{
    // the level SDL_mixer would play it at
    const gosAudio_ChannelInfo& ci = channel_info_[channel];
    const float volume = ci.fVolume * CHUNK_VOLUME / MAX_VOLUME;
    StereoGain gain = { volume * left_level(ci.fPanning), volume * right_level(ci.fPanning) };
    return gain;
}

void SoundEngine::setVolume(int channel, float volume)
{
    channel_info_[channel].fVolume = saturate(volume);
    if(!is_open_) // SDL_mixer must not be called then, it may even crash
        return;
    Mix_Volume(channel, (int)(channel_info_[channel].fVolume * MAX_VOLUME));
    std::lock_guard<std::mutex> lock(mutex_);
    files_[channel].gain = getGain(channel);
}

void SoundEngine::setPanning(int channel, float pan)
{
    channel_info_[channel].fPanning = clamp(pan, -1.0f, 1.0f); // -1 left ... +1 right
    if(!is_open_)
        return;
    applyPanning(channel, channel_info_[channel].fPanning);
    std::lock_guard<std::mutex> lock(mutex_);
    files_[channel].gain = getGain(channel);
}

void SoundEngine::play(int channel, bool loop)
{
    gosAudio* audio = (gosAudio*)channel_info_[channel].hAudio;
    // stop the old sound first: replacing it would drop the panning set here
    stop(channel);
    if(!audio || !is_open_)
        return;

    if(audio->file()) {
        // it has one position in the file, so it can only play on one channel
        for(int i = 0; i < NUM_CHANNELS; ++i) {
            if(playing_[i] == audio)
                stop(i);
        }
        // read the beginning here rather than on the audio thread
        if(audio->file()->isReady()) {
            audio->file()->rewind();
            audio->file()->prepare(1, loop);
        }

        std::lock_guard<std::mutex> lock(mutex_);
        FileChannel& fc = files_[channel];
        fc.file = audio->file();
        fc.loop = loop;
        fc.paused = false;
        fc.mixed = fc.gain;
    } else {
        applyPanning(channel, channel_info_[channel].fPanning);
        Mix_Chunk* chunk = audio->chunk();
        if(!chunk)
            return;
        if(Mix_PlayChannel(channel, chunk, loop ? -1 : 0) == -1) {
            SPEW(("AUDIO", "Mix_PlayChannel: %s\n", Mix_GetError()));
            return;
        }
    }
    playing_[channel] = audio;
    channel_info_[channel].ePlayMode = loop ? gosAudio_Loop : gosAudio_PlayOnce;
}

void SoundEngine::pause(int channel, bool paused)
{
    if(!is_open_)
        return;
    paused_[channel] = paused;
    if(paused)
        Mix_Pause(channel);
    else
        Mix_Resume(channel);
    std::lock_guard<std::mutex> lock(mutex_);
    files_[channel].paused = paused;
}

void SoundEngine::stop(int channel)
{
    if(is_open_)
        Mix_HaltChannel(channel);
    playing_[channel] = NULL;
    paused_[channel] = false;
    channel_info_[channel].ePlayMode = gosAudio_Stop;
    std::lock_guard<std::mutex> lock(mutex_);
    files_[channel].file = NULL;
}

gosAudio_PlayMode SoundEngine::getPlayMode(int channel)
{
    if(!is_open_)
        return gosAudio_Stop;
    bool playing = Mix_Playing(channel) != 0;
    if(!playing) {
        std::lock_guard<std::mutex> lock(mutex_);
        playing = files_[channel].file != NULL;
    }
    if(!playing)
        return gosAudio_Stop;
    return paused_[channel] ? gosAudio_Pause : channel_info_[channel].ePlayMode;
}

void SDLCALL SoundEngine::mix_streams(void* udata, Uint8* stream, int len)
{
    ((SoundEngine*)udata)->mixStreams((int16_t*)stream, len / OUTPUT_FRAME_SIZE);
}

// on the audio thread
void SoundEngine::mixStreams(int16_t* out, int frames)
{
    std::lock_guard<std::mutex> lock(mutex_);

    for(int i = 0; i < NUM_CHANNELS; ++i) {
        FileChannel& fc = files_[i];
        if(!fc.file || fc.paused || !fc.file->isReady())
            continue;
        fc.file->prepare(frames, fc.loop);
        const int mixed = mix_stream(fc.file->converted(), out, frames, fc.mixed, fc.gain);
        fc.mixed = fc.gain;
        if(mixed < frames)
            fc.file = NULL; // finished
    }

    for(size_t i = 0; i < streamedAudioList_.size(); ++i) {
        gosStreamedAudio* audio = streamedAudioList_[i];
        const StereoGain from = { audio->mixed_volume_, audio->mixed_volume_ };
        const StereoGain to = { audio->volume_, audio->volume_ };
        mix_stream(audio->stream_, out, frames, from, to);
        audio->mixed_volume_ = audio->volume_;
    }
}

SoundEngine* g_sound_engine = NULL;

////////////////////////////////////////////////////////////////////////////////
// possibly pass parameters
bool gos_CreateAudio() {
    if(!g_sound_engine) {
        g_sound_engine = new SoundEngine();
        // the original mixed at 22050 Hz, the rate of its sounds
        return g_sound_engine->init(Environment.audioRate > 0 ? Environment.audioRate : 48000);
    }
    return true;
}

////////////////////////////////////////////////////////////////////////////////
void gos_DestroyAudio() {
    if(g_sound_engine) {
        g_sound_engine->destroy();
        delete g_sound_engine;
        g_sound_engine = NULL;
    }
}

////////////////////////////////////////////////////////////////////////////////
// Converts samples to the output format, on another thread. The source is copied.
static gosAudio* convertSamples(const void* data, uint32_t size, SDL_AudioFormat src_fmt, int src_channels, int src_freq)
{
    const int dst_freq = g_sound_engine->getFrequency();
    const uint32_t src_frame_size = src_channels * SDL_AUDIO_BITSIZE(src_fmt) / 8;
    if(!src_frame_size || src_freq <= 0 || size < src_frame_size)
        return NULL;
    size -= size % src_frame_size;

    SDL_AudioCVT cvt;
    memset(&cvt, 0, sizeof(cvt));
    if(0 > SDL_BuildAudioCVT(&cvt, src_fmt, (Uint8)src_channels, src_freq, OUTPUT_FORMAT, OUTPUT_CHANNELS, dst_freq)) {
        SPEW(("AUDIO", "SDL_BuildAudioCVT: %s\n", SDL_GetError()));
        return NULL;
    }
    const std::vector<uint8_t> src((const uint8_t*)data, (const uint8_t*)data + size);
    if(!cvt.needed)
        return new gosAudio([src]() { return src; });

    return new gosAudio([src, cvt, src_frame_size, src_freq, dst_freq]() {
        // conversion is in-place
        SDL_AudioCVT c = cvt;
        std::vector<uint8_t> buf(src.size() * c.len_mult);
        memcpy(buf.data(), src.data(), src.size());
        c.buf = buf.data();
        c.len = (int)src.size();
        if(0 > SDL_ConvertAudio(&c))
            return std::vector<uint8_t>();

        // whole sample frames only, the rates don't have to be multiples of each other
        const uint32_t frames = (uint32_t)((uint64_t)(src.size() / src_frame_size) * dst_freq / src_freq);
        uint32_t dst_size = std::min(frames * OUTPUT_FRAME_SIZE, (uint32_t)c.len_cvt);
        dst_size -= dst_size % OUTPUT_FRAME_SIZE;
        return std::vector<uint8_t>(buf.begin(), buf.begin() + dst_size);
    });
}

//////////////////////////////////////////////////////////////////////////////////
// Creates a resource to be played later. The resource is NULL if that fails, or if there is no sound device.
//
void __stdcall gosAudio_CreateResource( HGOSAUDIO* hgosaudio, enum gosAudio_ResourceType res_type, const char* file_name, gosAudio_Format* ga_wf, void* data, int size, bool only2D)
{
    gosASSERT(hgosaudio);
    gosASSERT((res_type == gosAudio_UserMemory && data && ga_wf) || (res_type == gosAudio_UserMemoryDecode && data) ||
            (res_type == gosAudio_StreamedFile && file_name));

    *hgosaudio = NULL;
    if(!g_sound_engine || !g_sound_engine->isOpen() || size < 0)
        return;

    gosAudio* audio = NULL;
    if(res_type == gosAudio_UserMemory) {
        audio = convertSamples(data, (uint32_t)size, ga_wf->wBitsPerSample == 8 ? AUDIO_U8 : AUDIO_S16LSB,
                ga_wf->nChannels, ga_wf->nSamplesPerSec);
    } else {
        SDL_RWops* source = NULL;
        if(res_type == gosAudio_StreamedFile) {
            if(WaveFileStream* file = WaveFileStream::open(file_name, g_sound_engine->getFrequency()))
                audio = new gosAudio(file);
            else // compressed or unusual: let SDL decode all of it
                source = SDL_RWFromFile(file_name, "rb");
        } else {
            source = SDL_RWFromConstMem(data, size);
        }

        SDL_AudioSpec spec;
        Uint8* samples = NULL;
        Uint32 samples_size = 0;
        if(source && SDL_LoadWAV_RW(source, 1, &spec, &samples, &samples_size)) {
            WaveFileStream* file = res_type == gosAudio_StreamedFile ?
                WaveFileStream::fromSamples(samples, samples_size, spec, g_sound_engine->getFrequency()) : NULL;
            if(file) {
                audio = new gosAudio(file);
            } else {
                audio = convertSamples(samples, samples_size, spec.format, spec.channels, spec.freq);
                SDL_FreeWAV(samples);
            }
        }
    }

    if(!audio) {
        SPEW(("AUDIO", "gosAudio_CreateResource: Failed to load %s, %s\n", file_name ? file_name : "a sound", SDL_GetError()));
        return;
    }
    g_sound_engine->addAudio(audio);
    *hgosaudio = audio;
}

//////////////////////////////////////////////////////////////////////////////////
// Destroy a resource; any sounds currently playing using the ResourceID will be
//  stopped.
//  Any memory the SoundAPI associated with the resource will be freed.
//
void __stdcall gosAudio_DestroyResource( HGOSAUDIO* hgosaudio )
{
    gosASSERT(g_sound_engine && hgosaudio);

    gosAudio* audio = (gosAudio*)*hgosaudio;
    *hgosaudio = NULL;
    if(audio)
        g_sound_engine->deleteAudio(audio);
}

HGOSSTREAMEDAUDIO gosAudio_CreateStreamedResource(const gosAudio_Format* ga_wf)
{
    gosASSERT(g_sound_engine);
    gosASSERT(ga_wf->wBitsPerSample==8 || ga_wf->wBitsPerSample==16 || ga_wf->wBitsPerSample==32);
    if(!g_sound_engine->isOpen() || ga_wf->nSamplesPerSec == 0 || ga_wf->nChannels < 1 || ga_wf->nChannels > 2)
        return NULL;

    gosStreamedAudio* audio = new gosStreamedAudio(ga_wf->wBitsPerSample, ga_wf->nChannels, ga_wf->nSamplesPerSec,
            g_sound_engine->getFrequency());
    g_sound_engine->addStreamedAudio(audio);
    return audio;
}

void gosAudio_DestroyStreamedResource( HGOSSTREAMEDAUDIO* hgosaudio )
{
    gosASSERT(g_sound_engine && hgosaudio);
    gosStreamedAudio* audio = *hgosaudio;
    *hgosaudio = NULL;
    if(audio)
        g_sound_engine->deleteStreamedAudio(audio);
}

void gosAudio_EnqueueSamples(HGOSSTREAMEDAUDIO hgosaudio, void* buf, int bytes)
{
    gosASSERT(g_sound_engine && hgosaudio);
    g_sound_engine->queueStreamedAudio(hgosaudio, buf, bytes);
}

void gosAudio_SetStreamedVolume(HGOSSTREAMEDAUDIO hgosaudio, float volume)
{
    gosASSERT(g_sound_engine && hgosaudio);
    g_sound_engine->setStreamedVolume(hgosaudio, volume);
}

//////////////////////////////////////////////////////////////////////////////////
// This prepares the channel for a specific type of sound playback. Optimally,
// allocate only the properties that will need modification. Use a bitwise'd group
// of gosAudio_Properties to set what is needed.
//
void __stdcall gosAudio_AllocateChannelSliders( int Channel, DWORD properties)
{
    gosASSERT(g_sound_engine);
    g_sound_engine->getChannel(Channel)->dwProperties = properties;
}

//////////////////////////////////////////////////////////////////////////////////
// Prepare a channel to play a resource of any type.
//
void __stdcall gosAudio_AssignResourceToChannel( int Channel, HGOSAUDIO hgosaudio)
{
    gosASSERT(g_sound_engine);
    // this should only assign resource to channel but not play it
    g_sound_engine->getChannel(Channel)->hAudio = hgosaudio;
}

//////////////////////////////////////////////////////////////////////////////////
// Get and Set functions only operate if a channel has the property enabled
//  Channel number -1 used in SetVolume and SetPanning will alter the windows master
//  volume and balance
//
// The game only uses volume and panning: it works out distance and direction itself.
void __stdcall gosAudio_SetChannelSlider( int Channel, enum gosAudio_Properties prop, float value1, float value2, float value3)
{
    gosASSERT(g_sound_engine);
    g_sound_engine->getChannel(Channel); // checks the channel

    switch(prop) {
        case gosAudio_Common: break; //?
        case gosAudio_Volume: g_sound_engine->setVolume(Channel, value1); break;
        case gosAudio_Panning: g_sound_engine->setPanning(Channel, value1); break;
        default:
            PAUSE(("Slider not supported yet\n"));
    }
}

void __stdcall gosAudio_GetChannelSlider( int Channel, enum gosAudio_Properties prop, float* value1, float* value2, float* value3)
{
    gosASSERT(g_sound_engine);
    gosASSERT(value1);
    const gosAudio_ChannelInfo* ci = g_sound_engine->getChannel(Channel);

    switch(prop) {
        case gosAudio_Common: break; //?
        case gosAudio_Volume: *value1 = ci->fVolume; break;
        case gosAudio_Panning: *value1 = ci->fPanning; break; // -1 ... +1
        default:
            PAUSE(("Slider not supported yet\n"));
    }
}

//////////////////////////////////////////////////////////////////////////////////
// Play, Loop, Stop, Pause, or Continue a particular channel
//
void __stdcall gosAudio_SetChannelPlayMode( int Channel, enum gosAudio_PlayMode ga_pm )
{
    gosASSERT(g_sound_engine);
    g_sound_engine->getChannel(Channel); // checks the channel

    switch(ga_pm) {
        case gosAudio_PlayOnce: g_sound_engine->play(Channel, false); break;
        case gosAudio_Loop: g_sound_engine->play(Channel, true); break;
        case gosAudio_Pause: g_sound_engine->pause(Channel, true); break;
        case gosAudio_Continue: g_sound_engine->pause(Channel, false); break;
        case gosAudio_Stop: g_sound_engine->stop(Channel); break;
    }
}
//////////////////////////////////////////////////////////////////////////////////
// Determine the current play mode of a channel
//
gosAudio_PlayMode __stdcall gosAudio_GetChannelPlayMode( int Channel )
{
    gosASSERT(g_sound_engine);
    g_sound_engine->getChannel(Channel); // checks the channel
    return g_sound_engine->getPlayMode(Channel);
}
