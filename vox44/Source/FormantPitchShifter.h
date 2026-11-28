// VOX 44 - formant-preserving pitch shifter + independent formant shifter.
// Pure C++ (no JUCE dependency) so it can be unit-tested on its own.
//
// Method (all in the STFT domain, 2048-pt Hann, 75% overlap):
//   1. Estimate the spectral envelope (formants) with an iterated cepstral
//      "true envelope".
//   2. Divide it out -> flat "excitation" spectrum (the harmonics/pitch).
//   3. Shift the excitation with a peak-locked phase vocoder (Laroche/Dolson
//      "shifted peaks" method) -> pitch moves, vowel colour does not.
//   4. Warp the envelope by the formant ratio and multiply it back in.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vox
{
constexpr double kPi = 3.14159265358979323846;

// ---------------------------------------------------------------- FFT
class Fft
{
public:
    void init (int n)
    {
        size = n;
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        rev.assign ((size_t) n, 0);
        cosT.assign ((size_t) n / 2, 0.f);
        sinT.assign ((size_t) n / 2, 0.f);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b)
                if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
        for (int i = 0; i < n / 2; ++i)
        {
            const double a = -2.0 * kPi * i / n;
            cosT[(size_t) i] = (float) std::cos (a);
            sinT[(size_t) i] = (float) std::sin (a);
        }
    }

    void forward (float* re, float* im) const { run (re, im, false); }
    void inverse (float* re, float* im) const { run (re, im, true); } // not normalised

private:
    void run (float* re, float* im, bool inv) const
    {
        for (int i = 0; i < size; ++i)
        {
            const int j = rev[(size_t) i];
            if (j > i) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
        }
        for (int len = 2; len <= size; len <<= 1)
        {
            const int halfLen = len >> 1, step = size / len;
            for (int i = 0; i < size; i += len)
                for (int j = 0; j < halfLen; ++j)
                {
                    const float wr = cosT[(size_t) (j * step)];
                    const float wi = inv ? -sinT[(size_t) (j * step)] : sinT[(size_t) (j * step)];
                    const int a = i + j, b = a + halfLen;
                    const float tr = re[b] * wr - im[b] * wi;
                    const float ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr;  im[b] = im[a] - ti;
                    re[a] += tr;         im[a] += ti;
                }
        }
    }

    int size = 0;
    std::vector<int> rev;
    std::vector<float> cosT, sinT;
};

// ------------------------------------------------------ pitch + formant
class FormantPitchShifter
{
public:
    // Samples of delay between input and output (report this to the host).
    int getLatencySamples() const { return fftSize; }
    int debugPeriod() const { return lastPeriod; }
    float debugCut() const { return curCut; }

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        fftSize = sr <= 50000.0 ? 2048 : (sr <= 100000.0 ? 4096 : 8192);
        hop = fftSize / 4;
        half = fftSize / 2;
        mask = fftSize - 1;
        fft.init (fftSize);

        window.assign ((size_t) fftSize, 0.f);
        double sumSq = 0.0;
        for (int n = 0; n < fftSize; ++n)
        {
            const double w = 0.5 * (1.0 - std::cos (2.0 * kPi * n / fftSize));
            window[(size_t) n] = (float) w;
            sumSq += w * w;
        }
        olaScale = (float) (hop / sumSq / fftSize);

        // cepstral lifter limits (in samples of quefrency): keeps the slow spectral
        // shape (formants) and drops the harmonic comb. Adapts to the voice pitch.
        baseCut = std::max (8.0f, (float) (sr * 0.0016));
        maxCut  = std::max (baseCut, (float) (sr * 0.0045));
        minPeriod = (int) std::lround (sr / 500.0);
        maxPeriod = std::min (half - 1, (int) std::lround (sr / 60.0));
        curCut = baseCut;

        const size_t N = (size_t) fftSize, K1 = (size_t) half + 1;
        inRing.assign (N, 0.f);  outRing.assign (N, 0.f);
        re.assign (N, 0.f);      im.assign (N, 0.f);
        cr.assign (N, 0.f);      ci.assign (N, 0.f);
        mag.assign (K1, 0.f);    phA.assign (K1, 0.0);
        lastPh.assign (K1, 0.0); binFreq.assign (K1, 0.0);
        logMag.assign (K1, 0.f); tgt.assign (K1, 0.f);   lenv.assign (K1, 0.f);
        exRe.assign (K1, 0.f);   exIm.assign (K1, 0.f);
        yRe.assign (K1, 0.f);    yIm.assign (K1, 0.f);   yBest.assign (K1, 0.f);
        synPhase.assign (K1, 0.0);
        peaks.clear();           peaks.reserve (K1);

        smoothCoef = 1.0 - std::exp (-(double) hop / (sr * 0.05));
        reset();
    }

    void reset()
    {
        std::fill (inRing.begin(), inRing.end(), 0.f);
        std::fill (outRing.begin(), outRing.end(), 0.f);
        std::fill (lastPh.begin(), lastPh.end(), 0.0);
        std::fill (synPhase.begin(), synPhase.end(), 0.0);
        inPos = outPos = hopCount = 0;
        curPitch = tgtPitch;
        curFormant = tgtFormant;
    }

    // Both in semitones. Pitch keeps the vocal character; Formant moves it.
    void setShift (float pitchSemitones, float formantSemitones)
    {
        tgtPitch = pitchSemitones;
        tgtFormant = formantSemitones;
    }

    float process (float in)
    {
        inRing[(size_t) inPos] = in;
        inPos = (inPos + 1) & mask;

        const float out = outRing[(size_t) outPos];
        outRing[(size_t) outPos] = 0.f;
        outPos = (outPos + 1) & mask;

        if (++hopCount >= hop)
        {
            hopCount = 0;
            processFrame();
        }
        return out;
    }

private:
    static double wrapPi (double x) { return x - 2.0 * kPi * std::round (x / (2.0 * kPi)); }

    // real cepstrum (scaled by 1/N) of an even-symmetric log spectrum -> cr[0..N)
    void cepstrumOf (const float* logSpec)
    {
        const int K = half, N = fftSize;
        for (int k = 0; k <= K; ++k) { cr[(size_t) k] = logSpec[k]; ci[(size_t) k] = 0.f; }
        for (int k = 1; k < K; ++k)  { cr[(size_t) (N - k)] = logSpec[k]; ci[(size_t) (N - k)] = 0.f; }
        fft.forward (cr.data(), ci.data());
        const float invN = 1.f / (float) N;
        for (int q = 0; q < N; ++q) { cr[(size_t) q] *= invN; ci[(size_t) q] = 0.f; }
    }

    // lifter the cepstrum currently in cr[] and return to the log-spectrum -> lenv[0..K]
    void liftToLogSpectrum (float cut)
    {
        const int K = half, N = fftSize;
        const float flat = cut * 0.7f;
        for (int q = 0; q < N; ++q)
        {
            const int qq = q <= K ? q : N - q;
            float w;
            if (qq <= flat)     w = 1.f;
            else if (qq <= cut) w = 0.5f * (1.f + std::cos ((float) kPi * ((float) qq - flat) / (cut - flat)));
            else                w = 0.f;
            cr[(size_t) q] *= w;
            ci[(size_t) q] = 0.f;
        }
        fft.forward (cr.data(), ci.data());
        for (int k = 0; k <= K; ++k) lenv[(size_t) k] = cr[(size_t) k];
    }

    void processFrame()
    {
        const int N = fftSize, K = half;
        const double twoPi = 2.0 * kPi;

        curPitch   += (float) smoothCoef * (tgtPitch   - curPitch);
        curFormant += (float) smoothCoef * (tgtFormant - curFormant);
        const double pr = std::pow (2.0, curPitch / 12.0);
        const double fr = std::pow (2.0, curFormant / 12.0);
        const bool bypassSpectral = std::fabs (pr - 1.0) < 1e-4 && std::fabs (fr - 1.0) < 1e-4;

        // ---- gather + FFT
        for (int n = 0; n < N; ++n)
        {
            re[(size_t) n] = inRing[(size_t) ((inPos + n) & mask)] * window[(size_t) n];
            im[(size_t) n] = 0.f;
        }
        fft.forward (re.data(), im.data());

        // ---- analysis: magnitude, phase, true frequency (in bins)
        const double expct = twoPi * hop / N;
        for (int k = 0; k <= K; ++k)
        {
            const float rr = re[(size_t) k], ii = im[(size_t) k];
            mag[(size_t) k] = std::sqrt (rr * rr + ii * ii);
            const double ph = std::atan2 ((double) ii, (double) rr);
            const double d = wrapPi (ph - lastPh[(size_t) k] - k * expct);
            lastPh[(size_t) k] = ph;
            phA[(size_t) k] = ph;
            binFreq[(size_t) k] = k + d * N / (twoPi * hop);
        }

        if (bypassSpectral)
        {
            for (int k = 0; k <= K; ++k)
            {
                yRe[(size_t) k] = re[(size_t) k];
                yIm[(size_t) k] = im[(size_t) k];
                synPhase[(size_t) k] = phA[(size_t) k];
            }
        }
        else
        {
            // ---- spectral envelope (iterated cepstral "true envelope")
            for (int k = 0; k <= K; ++k)
                logMag[(size_t) k] = std::log (mag[(size_t) k] + 1e-6f);

            cepstrumOf (logMag.data());

            // voiced frame? the harmonic comb shows up as a cepstral peak at the pitch period
            float best = 0.f;  int bestQ = 0;
            for (int q = minPeriod; q <= maxPeriod; ++q)
                if (cr[(size_t) q] > best) { best = cr[(size_t) q]; bestQ = q; }
            float wantCut = baseCut;
            if (best > kVoicedThreshold)
                wantCut = std::min (maxCut, std::max (baseCut, 0.55f * (float) bestQ));
            curCut += 0.35f * (wantCut - curCut);
            lastPeriod = best > kVoicedThreshold ? bestQ : 0;

            liftToLogSpectrum (curCut);
            for (int it = 0; it < kEnvelopeIterations; ++it)
            {
                for (int k = 0; k <= K; ++k)
                    tgt[(size_t) k] = std::max (logMag[(size_t) k], lenv[(size_t) k]);
                cepstrumOf (tgt.data());
                liftToLogSpectrum (curCut);
            }

            // ---- excitation = spectrum / envelope
            for (int k = 0; k <= K; ++k)
            {
                const float inv = std::exp (-lenv[(size_t) k]);
                exRe[(size_t) k] = re[(size_t) k] * inv;
                exIm[(size_t) k] = im[(size_t) k] * inv;
                yRe[(size_t) k] = yIm[(size_t) k] = 0.f;
                yBest[(size_t) k] = -1.f;
            }

            // ---- peaks
            const float floorMag = 1e-6f; // absolute: quiet partials still get shifted (they are boosted by the envelope later)
            peaks.clear();
            for (int k = 1; k < K; ++k)
            {
                const float m = mag[(size_t) k];
                if (m <= floorMag) continue;
                if (m > mag[(size_t) k - 1] && m >= mag[(size_t) k + 1]
                    && (k < 2 || m > mag[(size_t) k - 2])
                    && (k + 2 > K || m >= mag[(size_t) k + 2]))
                    peaks.push_back (k);
            }

            // ---- peak-locked shift of the excitation
            const int numPeaks = (int) peaks.size();
            for (int i = 0; i < numPeaks; ++i)
            {
                const int kp = peaks[(size_t) i];
                int lo = i == 0 ? 0 : (peaks[(size_t) i - 1] + kp) / 2 + 1;
                int hi = i == numPeaks - 1 ? K : (kp + peaks[(size_t) i + 1]) / 2;
                // first/last region: don't drag rumble (below the lowest partial)
                // or hiss (above the highest) along with the shift
                if (i == 0 && numPeaks > 1)             lo = std::max (lo, kp - (hi - kp));
                if (i == numPeaks - 1 && numPeaks > 1)  hi = std::min (hi, kp + (kp - lo));

                const double fT = binFreq[(size_t) kp] * pr;
                const int kt = (int) std::lround (fT);
                if (kt < 0 || kt > K) continue;
                const int s = kt - kp;

                const double psi = synPhase[(size_t) kt] + twoPi * hop * fT / N;
                const double theta = psi - phA[(size_t) kp];
                const float c = (float) std::cos (theta), sn = (float) std::sin (theta);

                for (int k = lo; k <= hi; ++k)
                {
                    const int d = k + s;
                    if (d < 0 || d > K) continue;
                    const float xr = exRe[(size_t) k], xi = exIm[(size_t) k];
                    const float m2 = xr * xr + xi * xi;
                    if (m2 > yBest[(size_t) d])
                    {
                        yBest[(size_t) d] = m2;
                        yRe[(size_t) d] = xr * c - xi * sn;
                        yIm[(size_t) d] = xr * sn + xi * c;
                    }
                }
            }

            // ---- warp the envelope by the formant ratio and put it back
            for (int k = 0; k <= K; ++k)
            {
                const double src = k / fr;
                float le;
                if (src >= K) le = lenv[(size_t) K];
                else
                {
                    const int i0 = (int) src;
                    const float fr0 = (float) (src - i0);
                    le = lenv[(size_t) i0] * (1.f - fr0) + lenv[(size_t) i0 + 1] * fr0;
                }
                const float g = std::exp (le);
                yRe[(size_t) k] *= g;
                yIm[(size_t) k] *= g;
                synPhase[(size_t) k] = std::atan2 ((double) yIm[(size_t) k], (double) yRe[(size_t) k]);
            }
        }

        // ---- safety: formant moves can boost a lot of energy; cap the gain at +6 dB per frame
        if (!bypassSpectral)
        {
            double eIn = 0.0, eOut = 0.0;
            for (int k = 0; k <= K; ++k)
            {
                eIn  += (double) mag[(size_t) k] * mag[(size_t) k];
                eOut += (double) yRe[(size_t) k] * yRe[(size_t) k] + (double) yIm[(size_t) k] * yIm[(size_t) k];
            }
            if (eOut > 4.0 * eIn && eOut > 1e-12)
            {
                const float g = (float) std::sqrt (4.0 * eIn / eOut);
                for (int k = 0; k <= K; ++k) { yRe[(size_t) k] *= g; yIm[(size_t) k] *= g; }
            }
        }

        // ---- synthesis
        yIm[0] = 0.f;  yIm[(size_t) K] = 0.f;
        for (int k = 0; k <= K; ++k)
        {
            re[(size_t) k] = yRe[(size_t) k];
            im[(size_t) k] = yIm[(size_t) k];
        }
        for (int k = 1; k < K; ++k)
        {
            re[(size_t) (N - k)] =  yRe[(size_t) k];
            im[(size_t) (N - k)] = -yIm[(size_t) k];
        }
        fft.inverse (re.data(), im.data());

        for (int n = 0; n < N; ++n)
            outRing[(size_t) ((outPos + n) & mask)] += re[(size_t) n] * window[(size_t) n] * olaScale;
    }

    static constexpr int kEnvelopeIterations = 2;
    static constexpr float kVoicedThreshold = 0.10f;

    double sr = 44100.0, smoothCoef = 0.1;
    int fftSize = 2048, hop = 512, half = 1024, mask = 2047;
    int inPos = 0, outPos = 0, hopCount = 0;
    float olaScale = 1.f;
    float tgtPitch = 0.f, tgtFormant = 0.f, curPitch = 0.f, curFormant = 0.f;

    Fft fft;
    float baseCut = 70.f, maxCut = 200.f, curCut = 70.f;
    int minPeriod = 88, maxPeriod = 735, lastPeriod = 0;
    std::vector<float> window;
    std::vector<float> inRing, outRing, re, im, cr, ci;
    std::vector<float> mag, logMag, tgt, lenv, exRe, exIm, yRe, yIm, yBest;
    std::vector<double> phA, lastPh, binFreq, synPhase;
    std::vector<int> peaks;
};

} // namespace vox
