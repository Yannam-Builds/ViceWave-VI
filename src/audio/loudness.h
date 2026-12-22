// Song loudness the way ITU-R BS.1770-4 / EBU R128 defines it (integrated, gated), plus the sample peak.
// Written from the standard: K-weighting (a high shelf, then a high-pass), mean square over 400 ms blocks
// every 100 ms, an absolute gate at -70 LUFS and a relative gate 10 LU under the absolute-gated level.
#pragma once
#include <cmath>
#include <cstddef>
#include <vector>

struct Loudness { float lufs = -100, peak = 0; };

class LoudnessMeter {
    struct Biquad {
        double b0, b1, b2, a1, a2, z1[2]{}, z2[2]{};
        double run(double x, int c) {
            const double y = b0 * x + z1[c];
            z1[c] = b1 * x - a1 * y + z2[c];
            z2[c] = b2 * x - a2 * y;
            return y;
        }
    };
    Biquad shelf{}, highpass{};
    size_t sub = 0, subLen;       // samples per 100 ms
    double subSum = 0;
    std::vector<double> subs;     // mean square of each 100 ms piece (both channels summed)
    float peak = 0;
public:
    explicit LoudnessMeter(int rate) : subLen(size_t(rate / 10)) {
        const double pi = 3.14159265358979323846;
        {   // stage 1: high shelf, +4 dB above ~1.7 kHz (the head's effect)
            const double f0 = 1681.974450955533, gain = 3.999843853973347, q = 0.7071752369554196;
            const double k = std::tan(pi * f0 / rate);
            const double vh = std::pow(10.0, gain / 20), vb = std::pow(vh, 0.4996667741545416);
            const double a0 = 1 + k / q + k * k;
            shelf.b0 = (vh + vb * k / q + k * k) / a0;
            shelf.b1 = 2 * (k * k - vh) / a0;
            shelf.b2 = (vh - vb * k / q + k * k) / a0;
            shelf.a1 = 2 * (k * k - 1) / a0;
            shelf.a2 = (1 - k / q + k * k) / a0;
        }
        {   // stage 2: high-pass around 38 Hz
            const double f0 = 38.13547087602444, q = 0.5003270373238773;
            const double k = std::tan(pi * f0 / rate);
            const double a0 = 1 + k / q + k * k;
            highpass.b0 = 1; highpass.b1 = -2; highpass.b2 = 1;
            highpass.a1 = 2 * (k * k - 1) / a0;
            highpass.a2 = (1 - k / q + k * k) / a0;
        }
    }
    void add(const short* stereo, size_t frames) {
        for (size_t i = 0; i < frames; ++i) {
            double e = 0;
            for (int c = 0; c < 2; ++c) {
                const double x = stereo[2 * i + c] / 32768.0;
                const float ax = float(std::fabs(x));
                if (ax > peak) peak = ax;
                const double y = highpass.run(shelf.run(x, c), c);
                e += y * y;
            }
            subSum += e;
            if (++sub == subLen) { subs.push_back(subSum / subLen); subSum = 0; sub = 0; }
        }
    }
    Loudness result() const {
        Loudness r;
        r.peak = peak;
        std::vector<double> blocks;   // 400 ms blocks, 75% overlap
        for (size_t i = 3; i < subs.size(); ++i) blocks.push_back((subs[i] + subs[i - 1] + subs[i - 2] + subs[i - 3]) / 4);
        auto lufs = [](double z) { return -0.691 + 10 * std::log10(z); };
        double sum = 0;
        size_t n = 0;
        for (double z : blocks) if (z > 0 && lufs(z) > -70) { sum += z; ++n; }
        if (!n) return r;
        const double gate = lufs(sum / n) - 10;
        sum = 0; n = 0;
        for (double z : blocks) if (z > 0 && lufs(z) > -70 && lufs(z) > gate) { sum += z; ++n; }
        if (n) r.lufs = float(lufs(sum / n));
        return r;
    }
};
