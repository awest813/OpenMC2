#include "doctest/doctest.h"

#include "gameos.hpp"
#include "mclib.h"
#include "../GameOS/gameos/utils/audio_resampler.h"
#include "mathfunc.h"
#include "soundsys.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace {

// 16 bit mono PCM WAV with a short sine tone
void write_test_wav(const char* path)
{
    const uint32_t rate = 22050;
    std::vector<int16_t> samples(rate / 10);
    for (size_t i = 0; i < samples.size(); ++i)
        samples[i] = (int16_t)(8000.0 * std::sin(i * 2.0 * 3.14159265 * 440.0 / rate));

    const uint32_t data_size = (uint32_t)(samples.size() * sizeof(int16_t));
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
    auto u16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
    f.write("RIFF", 4); u32(36 + data_size); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
    f.write("data", 4); u32(data_size);
    f.write((const char*)samples.data(), data_size);
}

struct AudioFixture {
    bool ok;
    AudioFixture()
    {
        // no sound card needed
#ifdef _WIN32
        _putenv_s("SDL_AUDIODRIVER", "dummy");
#else
        setenv("SDL_AUDIODRIVER", "dummy", 1);
#endif
        ok = gos_CreateAudio();
        write_test_wav("beep.wav");
    }
    ~AudioFixture() { gos_DestroyAudio(); }
};

} // namespace

TEST_CASE("Audio: volume uses the full SDL_mixer range without saturating")
{
    AudioFixture audio;
    REQUIRE(audio.ok);

    HGOSAUDIO res = NULL;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "beep.wav");
    REQUIRE(res != NULL);
    gosAudio_AssignResourceToChannel(0, res);

    gosAudio_SetChannelSlider(0, gosAudio_Volume, 1.0f);
    CHECK(Mix_Volume(0, -1) == MIX_MAX_VOLUME);
    gosAudio_SetChannelSlider(0, gosAudio_Volume, 0.5f);
    CHECK(Mix_Volume(0, -1) == MIX_MAX_VOLUME / 2);
    gosAudio_SetChannelSlider(0, gosAudio_Volume, 0.0f);
    CHECK(Mix_Volume(0, -1) == 0);

    float volume = -1.0f;
    gosAudio_GetChannelSlider(0, gosAudio_Volume, &volume);
    CHECK(volume == 0.0f);

    gosAudio_DestroyResource(&res);
    CHECK(res == NULL);
}

TEST_CASE("Audio: panning can be read back")
{
    AudioFixture audio;
    REQUIRE(audio.ok);

    gosAudio_SetChannelSlider(1, gosAudio_Panning, 0.25f);
    float pan = 0.0f;
    gosAudio_GetChannelSlider(1, gosAudio_Panning, &pan);
    CHECK(pan == 0.25f);
}

TEST_CASE("Audio: resources that were never assigned to a channel can be destroyed")
{
    // they used to stay in the engine's list until shutdown; this checks the destroy path is clean
    // (no double free / use after free under ASan)
    AudioFixture audio;
    REQUIRE(audio.ok);

    for (int i = 0; i < 3; ++i) {
        HGOSAUDIO res = NULL;
        gosAudio_CreateResource(&res, gosAudio_StreamedFile, "beep.wav");
        REQUIRE(res != NULL);
        gosAudio_DestroyResource(&res);
        CHECK(res == NULL);
    }
}

namespace {

struct Capture { double left = 0.0, right = 0.0; };

void SDLCALL capture_mix(void* udata, Uint8* stream, int len)
{
    Capture* c = (Capture*)udata;
    const int16_t* s = (const int16_t*)stream;
    for (int i = 0; i + 1 < len / 2; i += 2) {
        c->left += std::abs((double)s[i]);
        c->right += std::abs((double)s[i + 1]);
    }
}

// plays the resource on the channel and measures how loud each side of the mixed output is
Capture play_and_measure(int channel, HGOSAUDIO res)
{
    Capture c;
    gosAudio_AssignResourceToChannel(channel, res);
    Mix_SetPostMix(capture_mix, &c);
    gosAudio_SetChannelPlayMode(channel, gosAudio_Loop);
    SDL_Delay(200);
    Mix_SetPostMix(NULL, NULL);
    gosAudio_SetChannelPlayMode(channel, gosAudio_Stop);
    return c;
}

} // namespace

TEST_CASE("Audio: panning turns down the opposite side only")
{
    AudioFixture audio;
    REQUIRE(audio.ok);
    HGOSAUDIO res = NULL;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "beep.wav");
    REQUIRE(res != NULL);
    gosAudio_SetChannelSlider(2, gosAudio_Volume, 1.0f);

    Capture c = play_and_measure(2, res);
    REQUIRE(c.left > 0.0);
    CHECK(c.left == c.right);

    gosAudio_SetChannelSlider(2, gosAudio_Panning, 1.0f);
    c = play_and_measure(2, res);
    CHECK(c.left == 0.0);
    CHECK(c.right > 0.0);

    // SDL_mixer drops the panning when a sound ends, it has to survive a replay
    c = play_and_measure(2, res);
    CHECK(c.left == 0.0);

    gosAudio_SetChannelSlider(2, gosAudio_Panning, -0.5f);
    c = play_and_measure(2, res);
    CHECK(c.right / c.left == doctest::Approx(0.5).epsilon(0.02));

    gosAudio_SetChannelSlider(2, gosAudio_Panning, 0.0f);
    c = play_and_measure(2, res);
    CHECK(c.left > 0.0);
    CHECK(c.left == c.right);

    gosAudio_DestroyResource(&res);
}

TEST_CASE("Audio: sounds on the right of the screen pan right at every camera rotation")
{
    for (float rot = -180.0f; rot <= 180.0f; rot += 15.0f) {
        CAPTURE(rot);
        // where Camera::moveRight/moveUp move the camera
        Stuff::Vector3D right(-1.0f, 0.0f, 0.0f), up(0.0f, -1.0f, 0.0f);
        OppRotate(right, rot);
        OppRotate(up, rot);

        // eye - sound position, for sounds 100 units away
        Stuff::Vector3D offset;
        offset.Multiply(right, -100.0f);
        CHECK(stereoPan(offset, rot, 200.0f) == doctest::Approx(0.5f));
        CHECK(stereoPan(offset, rot, 50.0f) == 1.0f);
        offset.Multiply(right, 100.0f);
        CHECK(stereoPan(offset, rot, 200.0f) == doctest::Approx(-0.5f));
        offset.Multiply(up, -100.0f);
        CHECK(std::abs(stereoPan(offset, rot, 200.0f)) < 1e-4f);
    }
}

namespace {

struct Recording { int first = -1, last = -1, frames = 0, crossings = 0; int prev = 0; };

void SDLCALL record_mix(void* udata, Uint8* stream, int len)
{
    Recording* r = (Recording*)udata;
    const int16_t* s = (const int16_t*)stream;
    for (int i = 0; i + 1 < len / 2; i += 2, ++r->frames) {
        if (std::abs((int)s[i]) > 100) {
            if (r->first < 0)
                r->first = r->frames;
            r->last = r->frames;
        }
        if ((s[i] > 0) != (r->prev > 0))
            ++r->crossings;
        r->prev = s[i];
    }
}

} // namespace

namespace {

// Microsoft ADPCM like the game's music: every block is a flat 8000 or -8000, so together a square wave.
// With 4 bits for each sample a block of 256 bytes holds 500, two of them in its header
void write_adpcm_wav(const char* path, int blocks)
{
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
    auto u16 = [&](int v) { const uint16_t s = (uint16_t)v; f.write((const char*)&s, 2); };
    const uint32_t data_size = blocks * 256;
    f.write("RIFF", 4); u32(4 + 58 + 8 + data_size); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(50); u16(2); u16(1); u32(22050); u32(22050 * 256 / 500); u16(256); u16(4);
    u16(32); u16(500); u16(7);
    for (int c : { 256, 0, 512, -256, 0, 0, 192, 64, 240, 0, 460, -208, 392, -232 })
        u16(c);
    f.write("data", 4); u32(data_size);
    for (int b = 0; b < blocks; ++b) {
        const int level = b % 2 ? -8000 : 8000;
        f.put(0); // the next sample is like the one before
        u16(16); u16(level); u16(level);
        for (int i = 0; i < 249; ++i)
            f.put(0);
    }
}

} // namespace

TEST_CASE("Audio: compressed files are played completely, and again")
{
    for (int rate : { 22050, 48000 }) {
        CAPTURE(rate);
        Environment.audioRate = rate;
        AudioFixture audio;
        REQUIRE(audio.ok);
        write_adpcm_wav("music.wav", 10);
        HGOSAUDIO res = NULL;
        gosAudio_CreateResource(&res, gosAudio_StreamedFile, "music.wav");
        REQUIRE(res != NULL);
        gosAudio_AssignResourceToChannel(0, res);
        gosAudio_SetChannelSlider(0, gosAudio_Volume, 1.0f);
        for (int time = 0; time < 2; ++time) {
            Recording r;
            Mix_SetPostMix(record_mix, &r);
            gosAudio_SetChannelPlayMode(0, gosAudio_PlayOnce);
            CHECK(gosAudio_GetChannelPlayMode(0) == gosAudio_PlayOnce);
            SDL_Delay(500);
            Mix_SetPostMix(NULL, NULL);
            CHECK(gosAudio_GetChannelPlayMode(0) == gosAudio_Stop);
            const int expected = 5000 * rate / 22050;
            CHECK(std::abs(r.last - r.first + 1 - expected) < rate / 500);
            CHECK(r.crossings >= 9);
        }
        gosAudio_DestroyResource(&res);

        // destroyed while it is loaded, or played and then destroyed
        for (int i = 0; i < 20; ++i) {
            gosAudio_CreateResource(&res, gosAudio_StreamedFile, "music.wav");
            REQUIRE(res != NULL);
            gosAudio_AssignResourceToChannel(0, res);
            if (i % 2)
                gosAudio_SetChannelPlayMode(0, gosAudio_Loop);
            gosAudio_DestroyResource(&res);
        }
    }

    // cut off in the header: silent, but it ends
    {
        AudioFixture audio;
        std::ofstream("broken.wav", std::ios::binary).write("RIFF\x40\0\0\0WAVEfmt \x32\0\0\0\x02\0\x01\0\x22\x56\0\0\0\0\0\0\0\x01\x04\0", 36);
        HGOSAUDIO res = NULL;
        gosAudio_CreateResource(&res, gosAudio_StreamedFile, "broken.wav");
        if (res) {
            gosAudio_AssignResourceToChannel(0, res);
            gosAudio_SetChannelPlayMode(0, gosAudio_Loop);
            SDL_Delay(200);
            CHECK(gosAudio_GetChannelPlayMode(0) == gosAudio_Stop);
            gosAudio_DestroyResource(&res);
        }
    }
    Environment.audioRate = 0;
}

TEST_CASE("Audio: sounds keep their length and pitch at every output rate")
{
    // the beep: 0.1 s at 440 Hz, recorded at 22050 Hz
    for (int rate : { 0, 22050, 44100, 48000, 96000 }) {
        CAPTURE(rate);
        Environment.audioRate = rate;
        AudioFixture audio;
        REQUIRE(audio.ok);
        int opened = 0, channels = 0;
        Uint16 format = 0;
        Mix_QuerySpec(&opened, &format, &channels);
        CHECK(opened == (rate ? rate : 48000));

        HGOSAUDIO res = NULL;
        gosAudio_CreateResource(&res, gosAudio_StreamedFile, "beep.wav");
        REQUIRE(res != NULL);
        gosAudio_AssignResourceToChannel(0, res);
        gosAudio_SetChannelSlider(0, gosAudio_Volume, 1.0f);
        Recording r;
        Mix_SetPostMix(record_mix, &r);
        gosAudio_SetChannelPlayMode(0, gosAudio_PlayOnce);
        SDL_Delay(400);
        Mix_SetPostMix(NULL, NULL);

        REQUIRE(r.first >= 0);
        CHECK((double)(r.last - r.first) / opened == doctest::Approx(0.1).epsilon(0.03));
        CHECK(r.crossings >= 86);
        CHECK(r.crossings <= 91);
        gosAudio_DestroyResource(&res);
    }
    Environment.audioRate = 0;
}

namespace {

// 16 bit WAV with a constant level: the output shows directly how loud it is played
void write_level_wav(const char* path, int16_t level, double seconds, int channels = 1, uint32_t rate = 22050,
        uint32_t claimed_size = 0)
{
    const std::vector<int16_t> samples((size_t)(rate * seconds) * channels, level);
    const uint32_t data_size = (uint32_t)(samples.size() * sizeof(int16_t));
    std::ofstream f(path, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); };
    auto u16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
    f.write("RIFF", 4); u32(36 + data_size); f.write("WAVE", 4);
    f.write("fmt ", 4); u32(16); u16(1); u16((uint16_t)channels); u32(rate); u32(rate * 2 * channels);
    u16((uint16_t)(2 * channels)); u16(16);
    f.write("data", 4); u32(claimed_size ? claimed_size : data_size);
    f.write((const char*)samples.data(), data_size);
}

std::vector<uint8_t> read_all(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

// what came out of the mixer, left side
struct Output {
    std::vector<int16_t> left;
    static void SDLCALL callback(void* udata, Uint8* stream, int len)
    {
        const int16_t* s = (const int16_t*)stream;
        for (int i = 0; i + 1 < len / 2; i += 2)
            ((Output*)udata)->left.push_back(s[i]);
    }
    void start() { left.clear(); Mix_SetPostMix(callback, this); }
    void stop() { Mix_SetPostMix(NULL, NULL); }
    void record(int ms) { start(); SDL_Delay(ms); stop(); }
    int peak() const
    {
        int p = 0;
        for (int16_t s : left) p = std::max(p, std::abs((int)s));
        return p;
    }
    int biggest_step() const
    {
        int d = 0;
        for (size_t i = 1; i < left.size(); ++i) d = std::max(d, std::abs(left[i] - left[i - 1]));
        return d;
    }
};

// machines running the tests can be slow, so wait for it rather than for a fixed time
bool stops(int channel)
{
    for (int i = 0; i < 500 && gosAudio_GetChannelPlayMode(channel) != gosAudio_Stop; ++i)
        SDL_Delay(10);
    return gosAudio_GetChannelPlayMode(channel) == gosAudio_Stop;
}

// the level of a sound at full volume: SDL_mixer's 128 steps, of which the game's sounds use 50
int played(int level, double volume = 1.0) { return (int)(level * volume * 50 / 128); }

} // namespace

TEST_CASE("Audio: a streamed file and a sound in memory are equally loud")
{
    AudioFixture audio;
    REQUIRE(audio.ok);
    write_level_wav("level.wav", 16000, 4.0);
    std::vector<uint8_t> wave = read_all("level.wav");

    HGOSAUDIO file = NULL, memory = NULL;
    gosAudio_CreateResource(&file, gosAudio_StreamedFile, "level.wav");
    gosAudio_CreateResource(&memory, gosAudio_UserMemoryDecode, NULL, NULL, wave.data(), (int)wave.size());
    REQUIRE(file != NULL);
    REQUIRE(memory != NULL);

    for (HGOSAUDIO res : { file, memory }) {
        gosAudio_AssignResourceToChannel(3, res);
        gosAudio_SetChannelSlider(3, gosAudio_Volume, 0.5f);
        gosAudio_SetChannelPlayMode(3, gosAudio_PlayOnce);
        SDL_Delay(100);
        Output out;
        out.record(150);
        gosAudio_SetChannelPlayMode(3, gosAudio_Stop);
        CHECK(std::abs(out.peak() - played(16000, 0.5)) <= 32);
    }
    gosAudio_DestroyResource(&file);
    gosAudio_DestroyResource(&memory);
}

TEST_CASE("Audio: streamed files loop without a gap, pause, continue and end")
{
    AudioFixture audio;
    REQUIRE(audio.ok);
    write_level_wav("level.wav", 16000, 0.15);
    HGOSAUDIO res = NULL;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "level.wav");
    REQUIRE(res != NULL);
    gosAudio_AssignResourceToChannel(17, res);
    gosAudio_SetChannelSlider(17, gosAudio_Volume, 1.0f);

    CHECK(gosAudio_GetChannelPlayMode(17) == gosAudio_Stop);
    gosAudio_SetChannelPlayMode(17, gosAudio_Loop);
    CHECK(gosAudio_GetChannelPlayMode(17) == gosAudio_Loop);
    SDL_Delay(100);
    Output out;
    out.record(500);
    REQUIRE(out.left.size() > 8192); // longer than the file
    CHECK(out.peak() <= played(16000) + 32);
    CHECK(out.biggest_step() < 64); // a gap would be a step to 0 and back

    gosAudio_SetChannelPlayMode(17, gosAudio_Pause);
    CHECK(gosAudio_GetChannelPlayMode(17) == gosAudio_Pause);
    out.record(150);
    CHECK(out.peak() == 0);
    gosAudio_SetChannelPlayMode(17, gosAudio_Continue);
    CHECK(gosAudio_GetChannelPlayMode(17) == gosAudio_Loop);
    out.record(250);
    CHECK(out.peak() > played(15000));

    gosAudio_SetChannelPlayMode(17, gosAudio_PlayOnce);
    CHECK(gosAudio_GetChannelPlayMode(17) == gosAudio_PlayOnce);
    CHECK(stops(17));

    // destroying it while it plays stops the channel, even if another sound was assigned meanwhile
    gosAudio_SetChannelPlayMode(17, gosAudio_Loop);
    gosAudio_AssignResourceToChannel(17, NULL);
    gosAudio_DestroyResource(&res);
    CHECK(gosAudio_GetChannelPlayMode(17) == gosAudio_Stop);
    out.record(100);
    CHECK(out.peak() == 0);
}

TEST_CASE("Audio: volume changes of streamed files are smooth")
{
    AudioFixture audio;
    REQUIRE(audio.ok);
    write_level_wav("level.wav", 30000, 4.0);
    HGOSAUDIO res = NULL;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "level.wav");
    REQUIRE(res != NULL);
    gosAudio_AssignResourceToChannel(16, res);
    gosAudio_SetChannelSlider(16, gosAudio_Volume, 1.0f);
    gosAudio_SetChannelPlayMode(16, gosAudio_PlayOnce);
    SDL_Delay(100);
    Output out;
    out.start();
    SDL_Delay(100);
    gosAudio_SetChannelSlider(16, gosAudio_Volume, 0.0f);
    SDL_Delay(400);
    out.stop();
    CHECK(out.peak() > played(29000));
    CHECK(out.left.back() == 0);
    CHECK(out.biggest_step() < 64);
    gosAudio_DestroyResource(&res);
}

TEST_CASE("Audio: damaged and missing files are not played, wrong sizes are corrected")
{
    AudioFixture audio;
    REQUIRE(audio.ok);
    HGOSAUDIO res = (HGOSAUDIO)1;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "there_is_no_such_file.wav");
    CHECK(res == NULL);

    std::ofstream("garbage.wav", std::ios::binary) << "RIFF....WAVEfmt this is not a sound at all";
    res = (HGOSAUDIO)1;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "garbage.wav");
    CHECK(res == NULL);

    // says it is longer than it is
    write_level_wav("level.wav", 16000, 0.1, 2, 22050, 0x7ffffff0);
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "level.wav");
    REQUIRE(res != NULL);
    gosAudio_AssignResourceToChannel(0, res);
    gosAudio_SetChannelPlayMode(0, gosAudio_PlayOnce);
    CHECK(gosAudio_GetChannelPlayMode(0) == gosAudio_PlayOnce);
    CHECK(stops(0));
    gosAudio_DestroyResource(&res);
}

TEST_CASE("Audio: the sound of a movie has a volume and does not touch other sounds")
{
    AudioFixture audio;
    REQUIRE(audio.ok);
    gosAudio_Format format = {};
    format.nSamplesPerSec = 44100;
    format.nChannels = 2;
    format.wBitsPerSample = 32;
    std::vector<float> samples(4 * 2 * 44100, 0.5f); // four seconds
    const int bytes = (int)(samples.size() * sizeof(float));

    HGOSSTREAMEDAUDIO first = gosAudio_CreateStreamedResource(&format);
    HGOSSTREAMEDAUDIO second = gosAudio_CreateStreamedResource(&format);
    REQUIRE(first != NULL);
    REQUIRE(second != NULL);
    gosAudio_SetStreamedVolume(first, 0.5f);
    gosAudio_EnqueueSamples(first, samples.data(), bytes);
    SDL_Delay(120);
    Output out;
    out.record(120);
    CHECK(std::abs(out.peak() - 8192) < 100);

    // the queue of the other one goes on
    gosAudio_EnqueueSamples(second, samples.data(), bytes);
    gosAudio_DestroyStreamedResource(&first);
    CHECK(first == NULL);
    SDL_Delay(120);
    out.record(120);
    CHECK(std::abs(out.peak() - 16384) < 100);
    gosAudio_DestroyStreamedResource(&second);
}

TEST_CASE("Audio: the game runs without a sound device")
{
#ifdef _WIN32
    _putenv_s("SDL_AUDIODRIVER", "no_such_driver");
#else
    setenv("SDL_AUDIODRIVER", "no_such_driver", 1);
#endif
    CHECK_FALSE(gos_CreateAudio());
    HGOSAUDIO res = (HGOSAUDIO)1;
    gosAudio_CreateResource(&res, gosAudio_StreamedFile, "beep.wav");
    CHECK(res == NULL);
    gosAudio_AssignResourceToChannel(1, res);
    gosAudio_SetChannelSlider(1, gosAudio_Volume, 0.5f);
    gosAudio_SetChannelPlayMode(1, gosAudio_PlayOnce);
    CHECK(gosAudio_GetChannelPlayMode(1) == gosAudio_Stop);
    gosAudio_DestroyResource(&res);
    gosAudio_Format format = {};
    format.nSamplesPerSec = 44100;
    format.nChannels = 2;
    format.wBitsPerSample = 32;
    CHECK(gosAudio_CreateStreamedResource(&format) == NULL);
    gos_DestroyAudio();
}

namespace {

// the game's sound system with two tunes and a rain sound, without its data files
struct TestSoundSystem : public SoundSystem {
    char names[2][16];
    char* ids[2];
    bool loops[2];
    float volumes[2];
    SoundBite bites[2];
    std::vector<uint8_t> rain;

    TestSoundSystem()
    {
        strcpy(names[0], "tune0");
        strcpy(names[1], "tune1");
        ids[0] = names[0];
        ids[1] = names[1];
        loops[0] = loops[1] = true;
        volumes[0] = 0.5f;
        volumes[1] = 1.0f;
        digitalMusicIds = ids;
        digitalMusicLoopFlags = loops;
        digitalMusicVolume = volumes;
        numDMS = 2;
        streamFadeDownTime = 1.0f;

        write_level_wav("rain.wav", 8000, 0.3);
        rain = read_all("rain.wav");
        memset(bites, 0, sizeof(bites));
        bites[1].biteData = rain.data();
        bites[1].volume = 1.0f;
        bites[1].resourceHandle = createWaveResource(rain.data(), (unsigned long)rain.size());
        sounds = bites;
        numSoundBites = 2;

        setDigitalMasterVolume(255);
        setMusicVolume(255);
        setSFXVolume(255);
    }
    virtual bool getListener(Stuff::Vector3D& position, float& rotation)
    {
        position = Stuff::Vector3D(0.0f, 0.0f, 0.0f);
        rotation = 0.0f;
        return true;
    }
    float volume(int channel)
    {
        float v = -1.0f;
        gosAudio_GetChannelSlider(channel, gosAudio_Volume, &v);
        return v;
    }
    void run(float seconds)
    {
        frameLength = 0.05f;
        for (float t = 0.0f; t < seconds - 0.01f; t += frameLength)
            update();
    }
    bool tuneLoaded(int stream) { return (stream == 1 ? stream1Handle : stream2Handle) != NULL; }
};

struct SoundSystemFixture : public AudioFixture {
    char oldPath[80];
    bool oldSound, oldMusic;
    SoundSystemFixture()
    {
        strncpy(oldPath, soundPath, sizeof(oldPath) - 1);
        oldPath[sizeof(oldPath) - 1] = 0;
        oldSound = useSound;
        oldMusic = useMusic;
        strcpy(soundPath, "./");
        useSound = useMusic = true;
        write_level_wav("tune0.wav", 16000, 0.3);
        write_level_wav("Tune1.WAV", 16000, 0.3);
    }
    ~SoundSystemFixture()
    {
        strcpy(soundPath, oldPath);
        useSound = oldSound;
        useMusic = oldMusic;
    }
};

} // namespace

TEST_CASE_FIXTURE(SoundSystemFixture, "Sound system: tunes fade into each other without jumps")
{
    REQUIRE(ok);
    TestSoundSystem s;
    const float full = 255.0f / 256.0f * 255.0f / 256.0f;

    s.playDigitalMusic(0);
    s.run(0.5f);
    // half way up, at the tune's own volume
    CHECK(s.volume(STREAM1CHANNEL) == doctest::Approx(full * 0.5f * 0.5f).epsilon(0.01));

    // the options screen sets the volume all the time, that must not end the fade
    s.setMusicVolume(255);
    CHECK(s.volume(STREAM1CHANNEL) == doctest::Approx(full * 0.5f * 0.5f).epsilon(0.01));

    s.run(0.2f);
    CHECK(s.volume(STREAM1CHANNEL) == doctest::Approx(full * 0.5f * 0.7f).epsilon(0.01));
    s.playDigitalMusic(1);  // found on disk although its name is in capitals
    REQUIRE(s.tuneLoaded(2));
    s.run(0.05f);
    // the old one goes down from where it was, at its own volume
    CHECK(s.volume(STREAM1CHANNEL) == doctest::Approx(full * 0.5f * 0.65f).epsilon(0.01));
    CHECK(s.volume(STREAM2CHANNEL) == doctest::Approx(full * 0.05f).epsilon(0.01));
    s.run(1.1f);
    CHECK_FALSE(s.tuneLoaded(1));
    CHECK(s.volume(STREAM2CHANNEL) == doctest::Approx(full).epsilon(0.01));
    CHECK(gosAudio_GetChannelPlayMode(STREAM2CHANNEL) == gosAudio_Loop);

    s.setDigitalMasterVolume(128);
    CHECK(s.volume(STREAM2CHANNEL) == doctest::Approx(full * 128 / 255).epsilon(0.01));
    s.stopDigitalMusic();
    CHECK_FALSE(s.isDigitalMusicPlaying());
}

TEST_CASE_FIXTURE(SoundSystemFixture, "Sound system: the rain stops and follows the volume")
{
    REQUIRE(ok);
    TestSoundSystem s;
    s.setIsRaining(1);
    s.run(0.2f);
    CHECK(gosAudio_GetChannelPlayMode(FIRE_CHANNEL) == gosAudio_Loop);
    CHECK(s.isPlayingSample(1));
    s.setSFXVolume(64);
    CHECK(s.volume(FIRE_CHANNEL) == doctest::Approx(0.25f * 255 / 256));

    s.setIsRaining(0);
    s.run(1.0f);
    CHECK(gosAudio_GetChannelPlayMode(FIRE_CHANNEL) == gosAudio_Stop);
    CHECK_FALSE(s.isPlayingSample(1));

    // and again
    s.setIsRaining(1);
    s.run(0.5f);
    CHECK(gosAudio_GetChannelPlayMode(FIRE_CHANNEL) == gosAudio_Loop);
}

TEST_CASE_FIXTURE(SoundSystemFixture, "Sound system: sounds fade with the distance from the camera")
{
    REQUIRE(ok);
    TestSoundSystem s;
    CHECK(s.playDigitalSample(1, Stuff::Vector3D(2000.0f, 0.0f, 0.0f)) == -1); // too far away
    const long near_by = s.playDigitalSample(1, Stuff::Vector3D(0.0f, 1.0f, 0.0f), true);
    const long far_away = s.playDigitalSample(1, Stuff::Vector3D(0.0f, 1200.0f, 0.0f), true);
    REQUIRE(near_by > 0);
    REQUIRE(far_away > 0);
    REQUIRE(near_by != far_away);
    CHECK(s.volume(near_by) > 0.95f);
    CHECK(s.volume(far_away) < 0.25f);
    CHECK(s.isChannelPlaying(far_away));
}

TEST_CASE_FIXTURE(SoundSystemFixture, "Sound system: voice-overs can be paused")
{
    REQUIRE(ok);
    TestSoundSystem s;
    write_level_wav("voice.wav", 16000, 0.4);
    CHECK(s.playDigitalStream("no_such_voice") == -1);
    CHECK(s.playDigitalStream("voice") == NO_ERR);
    s.run(0.1f);
    CHECK(gosAudio_GetChannelPlayMode(STREAM3CHANNEL) == gosAudio_PlayOnce);
    s.pauseSupportSample(true);
    SDL_Delay(600);
    s.run(0.1f);
    CHECK(s.isPlayingVoiceOver());
    s.pauseSupportSample(false);
    CHECK(gosAudio_GetChannelPlayMode(STREAM3CHANNEL) == gosAudio_PlayOnce);
    CHECK(stops(STREAM3CHANNEL));
    s.run(0.1f);
    CHECK_FALSE(s.isPlayingVoiceOver());
}

TEST_CASE_FIXTURE(SoundSystemFixture, "Sound system: damaged sounds are left out")
{
    REQUIRE(ok);
    std::vector<uint8_t> wave = read_all("beep.wav");
    CHECK(SoundSystem::createWaveResource(NULL, 0) == NULL);
    // cut off anywhere: no reading past the end, and at most a shorter sound
    for (size_t size = 0; size < 60; ++size) {
        CAPTURE(size);
        std::vector<uint8_t> part(wave.begin(), wave.begin() + size);
        part.shrink_to_fit();
        HGOSAUDIO res = SoundSystem::createWaveResource(part.data(), (unsigned long)size);
        CHECK((res != NULL) == (size >= 46)); // the header and one sample
        gosAudio_DestroyResource(&res);
    }
    wave[22] = wave[23] = 0; // no channels
    CHECK(SoundSystem::createWaveResource(wave.data(), (unsigned long)wave.size()) == NULL);
}

namespace {

// a sine at half volume, converted in pieces of the given size
std::vector<float> resample_sine(int src_rate, int dst_rate, double freq, int frames, int piece)
{
    AudioResampler r(src_rate, dst_rate);
    std::vector<float> out, in, buf(2 * 700);
    for (int done = 0; done < frames; done += piece) {
        const int n = std::min(piece, frames - done);
        in.clear();
        for (int i = done; i < done + n; ++i)
            in.push_back((float)(0.5 * std::sin(i * 2.0 * 3.14159265358979 * freq / src_rate)));
        r.put(in.data(), n, 1);
        if (done + n == frames)
            r.flush();
        while (int got = r.get(buf.data(), 700))
            for (int i = 0; i < got; ++i)
                out.push_back(buf[i * 2]);
    }
    return out;
}

} // namespace

TEST_CASE("Audio: resampling is exact and does not depend on how the sound is split up")
{
    const int rates[][2] = { { 22050, 48000 }, { 44100, 48000 }, { 22050, 44100 }, { 22050, 96000 },
                             { 11025, 48000 }, { 48000, 48000 }, { 48000, 22050 }, { 44100, 22050 } };
    for (const auto& rate : rates) {
        CAPTURE(rate[0]);
        CAPTURE(rate[1]);
        const int frames = 5000;
        const std::vector<float> whole = resample_sine(rate[0], rate[1], 440.0, frames, frames);
        CHECK(whole.size() == (size_t)(((int64_t)frames * rate[1] + rate[0] - 1) / rate[0]));

        double worst = 0.0; // the ends fade into the silence around the sound
        for (size_t i = 200; i + 200 < whole.size(); ++i)
            worst = std::max(worst, std::abs(whole[i] - 0.5 * std::sin(i * 2.0 * 3.14159265358979 * 440.0 / rate[1])));
        CHECK(worst < 0.0005);

        for (int piece : { 1, 37, 512, 1152, 4096 })
            CHECK(resample_sine(rate[0], rate[1], 440.0, frames, piece) == whole);
    }

    // what the lower rate can't hold is removed instead of coming back as another tone
    double loudest = 0.0;
    const std::vector<float> high = resample_sine(48000, 22050, 15000.0, 20000, 1000);
    for (size_t i = 200; i + 200 < high.size(); ++i)
        loudest = std::max(loudest, (double)std::abs(high[i]));
    CHECK(loudest < 0.005);
}
