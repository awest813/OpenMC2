#include "doctest/doctest.h"

#include "gameos.hpp"
#include "mclib.h"
#include "mathfunc.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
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
