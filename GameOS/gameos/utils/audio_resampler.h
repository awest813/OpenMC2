#ifndef AUDIO_RESAMPLER_H
#define AUDIO_RESAMPLER_H

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <algorithm>
#include <vector>

// Converts sound that arrives in pieces to float stereo (-1 .. 1) at another rate, with a windowed sinc filter.
// The result does not depend on how the input was split up, and nothing is lost at the end.
// (SDL_AudioStream clicks between pieces and drops the end of the sound in many SDL 2 versions.)
class AudioResampler {

    public:
        AudioResampler(int src_rate, int dst_rate): src_(src_rate), dst_(dst_rate), half_(0) {
            if(src_ != dst_)
                makeFilter();
            clear();
        }

        void clear() {
            in_.clear();
            base_ = 0;
            index_ = 0;
            frac_ = 0;
            flushed_ = false;
        }

        // interleaved samples, one or two channels
        void put(const uint8_t* data, int frames, int channels) {
            putScaled(data, frames, channels, 128.0f, 1.0f / 128.0f);
        }
        void put(const int16_t* data, int frames, int channels) {
            putScaled(data, frames, channels, 0.0f, 1.0f / 32768.0f);
        }
        void put(const float* data, int frames, int channels) {
            putScaled(data, frames, channels, 0.0f, 1.0f);
        }

        // no more input will follow
        void flush() { flushed_ = true; }

        // number of frames that can be taken out now
        int available() const {
            const int64_t end = base_ + (int64_t)(in_.size() / 2) - (flushed_ ? 0 : half_);
            const int64_t room = (end - index_) * dst_ - frac_;
            return room > 0 ? (int)((room + src_ - 1) / src_) : 0;
        }

        // returns the number of frames written (two floats each)
        int get(float* out, int frames) {
            frames = std::min(frames, available());
            for(int i = 0; i < frames; ++i, out += 2) {
                if(half_)
                    filter(out);
                else
                    memcpy(out, &in_[(size_t)(index_ - base_) * 2], 2 * sizeof(float));

                frac_ += src_;
                index_ += frac_ / dst_;
                frac_ %= dst_;
            }
            dropUsedInput();
            return frames;
        }

    private:
        static const int PHASES = 256;

        template <typename T>
        void putScaled(const T* data, int frames, int channels, float zero, float scale) {
            const size_t start = in_.size();
            in_.resize(start + (size_t)frames * 2);
            float* dst = in_.data() + start;
            for(int i = 0; i < frames; ++i, data += channels) {
                *dst++ = (data[0] - zero) * scale;
                *dst++ = (data[channels - 1] - zero) * scale;
            }
        }

        // weights of the input frames index - half + 1 .. index + half for PHASES + 1 positions in between
        void makeFilter() {
            const double pi = 3.14159265358979323846;
            // going down in rate, everything above the new range has to go
            const double cutoff = std::min(1.0, (double)dst_ / src_);
            half_ = (int)ceil(16.0 / cutoff);
            const int taps = half_ * 2;
            weights_.resize((size_t)(PHASES + 1) * taps);
            for(int p = 0; p <= PHASES; ++p) {
                float* w = &weights_[(size_t)p * taps];
                double sum = 0.0;
                for(int t = 0; t < taps; ++t) {
                    const double x = (t - half_ + 1) - (double)p / PHASES;
                    const double a = pi * x * cutoff;
                    const double r = x / half_;
                    const double window = fabs(r) >= 1.0 ? 0.0 : 0.42 + 0.5 * cos(pi * r) + 0.08 * cos(2.0 * pi * r);
                    const double v = (fabs(a) < 1e-9 ? 1.0 : sin(a) / a) * window;
                    w[t] = (float)v;
                    sum += v;
                }
                for(int t = 0; t < taps; ++t)
                    w[t] = (float)(w[t] / sum);
            }
        }

        void filter(float* out) const {
            const int taps = half_ * 2;
            const double phase = (double)frac_ * PHASES / dst_;
            const int p = (int)phase;
            const float blend = (float)(phase - p);
            const float* w0 = &weights_[(size_t)p * taps];
            const float* w1 = w0 + taps;

            // there is silence before the beginning and after the end
            const int64_t first = index_ - half_ + 1 - base_;
            const int64_t size = (int64_t)(in_.size() / 2);
            const int from = (int)std::max((int64_t)0, -first);
            const int to = (int)std::min((int64_t)taps, size - first);
            float left = 0.0f, right = 0.0f;
            for(int t = from; t < to; ++t) {
                const float w = w0[t] + (w1[t] - w0[t]) * blend;
                const float* s = &in_[(size_t)(first + t) * 2];
                left += s[0] * w;
                right += s[1] * w;
            }
            out[0] = left;
            out[1] = right;
        }

        void dropUsedInput() {
            // the oldest input the next output needs
            const int64_t first = half_ ? index_ - half_ + 1 : index_;
            const int64_t used = std::min(first - base_, (int64_t)(in_.size() / 2));
            if(used > 0) {
                in_.erase(in_.begin(), in_.begin() + (ptrdiff_t)(used * 2));
                base_ += used;
            }
        }

        int64_t src_;
        int64_t dst_;
        int half_;                      // input frames used on each side, 0 if the rates are the same
        std::vector<float> weights_;

        std::vector<float> in_;         // stereo
        int64_t base_;                  // number of the first frame in in_
        int64_t index_;                 // the next output is at the time of input frame index_ + frac_ / dst_
        int64_t frac_;
        bool flushed_;
};

#endif // AUDIO_RESAMPLER_H
