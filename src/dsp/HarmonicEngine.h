#pragma once

#include "FftEngine.h"
#include <vector>
#include <cmath>
#include <complex>
#include <cstddef>
#include <algorithm>

namespace dsp {

struct HarmonicFrame {
    float fundamentalFreqHz = 1000.0f;
    float fundamentalLevelDb = 0.0f;
    float thdPercent = 0.0f;
    float thdDb = -120.0f;
    float thdPlusNoisePercent = 0.0f;
    float thdPlusNoiseDb = -120.0f;

    // Harmonic levels H2..H8 in dBFS and dBc (relative to fundamental carrier)
    std::vector<float> harmonicFreqsHz;
    std::vector<float> harmonicLevelsDb;
    std::vector<float> harmonicRelativeDb; // dBc

    // Spectrum magnitude bins for graphical display
    std::vector<float> spectrumFreqsHz;
    std::vector<float> spectrumDb;
    bool hasData = false;
};

/**
 * High-Precision Laboratory-Grade Harmonic & THD/THD+N Engine.
 * Features:
 * 1. 7-term Blackman-Harris window (-180 dB sidelobe suppression) to eliminate spectral leakage.
 * 2. Parabolic peak interpolation for sub-bin frequency and amplitude accuracy.
 * 3. Exact power integration across harmonic bands for accurate THD and THD+N.
 */
class HarmonicEngine {
public:
    HarmonicEngine() {
        prepare(4096, 48000.0);
    }

    void prepare(std::size_t fftSize, double sampleRate) {
        fftSize_ = fftSize >= 2 ? fftSize : 4096;
        sampleRate_ = (std::isfinite(sampleRate) && sampleRate > 1000.0) ? sampleRate : 48000.0;
        fft_.prepare(fftSize_);
        windowed_.assign(fftSize_, 0.0);
        spec_.assign(fftSize_ / 2 + 1, {0.0, 0.0});
        binPower_.assign(fftSize_ / 2 + 1, 0.0);

        // Precompute periodic 7-term Blackman-Harris window (-180 dB sidelobe floor)
        // a0=0.27105, a1=0.433295, a2=0.218129, a3=0.065925, a4=0.010817, a5=0.000776, a6=0.000014
        window_.resize(fftSize_);
        constexpr double a0 = 0.27105;
        constexpr double a1 = 0.433295;
        constexpr double a2 = 0.218129;
        constexpr double a3 = 0.065925;
        constexpr double a4 = 0.010817;
        constexpr double a5 = 0.000776;
        constexpr double a6 = 0.000014;
        constexpr double twoPi = 6.283185307179586476925286766559;
        const double N = static_cast<double>(fftSize_);

        double winSum = 0.0;
        double winSumSq = 0.0;
        for (std::size_t i = 0; i < fftSize_; ++i) {
            const double phi = (twoPi * static_cast<double>(i)) / N;
            const double w = a0
                           - a1 * std::cos(phi)
                           + a2 * std::cos(2.0 * phi)
                           - a3 * std::cos(3.0 * phi)
                           + a4 * std::cos(4.0 * phi)
                           - a5 * std::cos(5.0 * phi)
                           + a6 * std::cos(6.0 * phi);
            window_[i] = w;
            winSum += w;
            winSumSq += w * w;
        }
        coherentGain_ = (winSum > 0.0) ? (winSum / N) : 1.0;
        enbwBins_ = (winSum > 0.0 && winSumSq > 0.0)
            ? ((N * winSumSq) / (winSum * winSum))
            : 1.0;
    }

    void processBlock(const double* meas, std::size_t numSamples, HarmonicFrame& frame) {
        if (!meas || numSamples < fftSize_) return;
        if (window_.size() != fftSize_ || binPower_.size() != (fftSize_ / 2 + 1)) {
            prepare(fftSize_, sampleRate_);
        }

        // Apply ultra-low sidelobe periodic 7-term window with NaN/Inf/subnormal sanitization
        for (std::size_t i = 0; i < fftSize_; ++i) {
            const double s = std::isfinite(meas[i]) ? meas[i] : 0.0;
            const double cleanS = (std::abs(s) > 1e-150) ? std::clamp(s, -1e12, 1e12) : 0.0;
            windowed_[i] = cleanS * window_[i];
        }

        fft_.forwardReal(windowed_.data(), spec_.data());

        const std::size_t numBins = fftSize_ / 2 + 1;
        const double binHz = sampleRate_ / static_cast<double>(fftSize_);
        const double normFactor = 1.0 / ((static_cast<double>(fftSize_) * 0.5) * coherentGain_);
        const double invEnbw = 1.0 / enbwBins_;

        frame.spectrumFreqsHz.resize(numBins);
        frame.spectrumDb.resize(numBins);

        const double dcMag = std::abs(spec_[0]) * (1.0 / (static_cast<double>(fftSize_) * coherentGain_));
        frame.spectrumFreqsHz[0] = 0.0f;
        frame.spectrumDb[0] = static_cast<float>(20.0 * std::log10(std::max(1e-8, dcMag)));
        binPower_[0] = 0.0;

        std::size_t peakBin = 1;
        double peakMag = 0.0;
        double totalPower = 0.0;

        for (std::size_t k = 1; k < numBins; ++k) {
            const double mag = std::abs(spec_[k]) * normFactor;
            const double pwr = (mag * mag) * invEnbw;
            binPower_[k] = pwr;

            frame.spectrumFreqsHz[k] = static_cast<float>(static_cast<double>(k) * binHz);
            frame.spectrumDb[k] = static_cast<float>(20.0 * std::log10(std::max(1e-8, mag)));

            // Sum broadband signal power across interior bins [1 .. numBins - 2]
            if (k + 1 < numBins) {
                totalPower += pwr;
                if (mag > peakMag) {
                    peakMag = mag;
                    peakBin = k;
                }
            }
        }

        if (peakMag <= 1e-6) {
            frame.hasData = false;
            return;
        }

        // Fundamental main-lobe power integration over [peakBin - 7 .. peakBin + 7]
        const std::size_t maxInteriorBin = (numBins > 2) ? (numBins - 2) : (numBins - 1);
        const std::size_t fundLo = (peakBin > 7) ? (peakBin - 7) : 1;
        const std::size_t fundHi = std::min(maxInteriorBin, peakBin + 7);
        double fundPower = 0.0;
        for (std::size_t k = fundLo; k <= fundHi; ++k) {
            fundPower += binPower_[k];
        }

        // Sub-bin peak frequency interpolation via log-magnitude parabola around peakBin
        double refinedPeakFreqHz = static_cast<double>(peakBin) * binHz;
        if (peakBin > 1 && peakBin + 1 < numBins) {
            const double m1 = std::abs(spec_[peakBin - 1]);
            const double m2 = std::abs(spec_[peakBin]);
            const double m3 = std::abs(spec_[peakBin + 1]);
            if (m1 > 1e-15 && m2 > 1e-15 && m3 > 1e-15) {
                const double p1 = std::log(m1);
                const double p2 = std::log(m2);
                const double p3 = std::log(m3);
                const double denom = (p1 - 2.0 * p2 + p3);
                if (std::abs(denom) > 1e-12) {
                    const double delta = 0.5 * (p1 - p3) / denom;
                    if (std::abs(delta) <= 1.0) {
                        refinedPeakFreqHz = (static_cast<double>(peakBin) + delta) * binHz;
                    }
                }
            }
        }

        frame.fundamentalFreqHz = static_cast<float>(refinedPeakFreqHz);
        frame.fundamentalLevelDb = static_cast<float>(10.0 * std::log10(std::max(1e-16, fundPower)));

        // Measure harmonics H2 through H8 via ENBW-normalized narrowband lobe integration [hBin - 5 .. hBin + 5]
        frame.harmonicFreqsHz.clear();
        frame.harmonicLevelsDb.clear();
        frame.harmonicRelativeDb.clear();

        double sumHarmPower = 0.0;
        std::size_t prevHarmHi = fundHi;

        for (int h = 2; h <= 8; ++h) {
            const double targetFreq = refinedPeakFreqHz * static_cast<double>(h);
            if (targetFreq >= sampleRate_ * 0.5) break;

            const auto hBinSigned = std::llround(targetFreq / binHz);
            if (hBinSigned < 1) continue;
            const auto hBin = static_cast<std::size_t>(hBinSigned);
            if (hBin >= numBins - 1) break;

            const std::size_t rawLo = (hBin > 5) ? (hBin - 5) : 1;
            const std::size_t hLo = std::max(rawLo, prevHarmHi + 1);
            const std::size_t hHi = std::min(maxInteriorBin, hBin + 5);

            double harmPower = 0.0;
            if (hLo <= hHi) {
                for (std::size_t k = hLo; k <= hHi; ++k) {
                    harmPower += binPower_[k];
                }
                prevHarmHi = hHi;
            }

            sumHarmPower += harmPower;

            const float hDb = static_cast<float>(10.0 * std::log10(std::max(1e-16, harmPower)));
            frame.harmonicFreqsHz.push_back(static_cast<float>(targetFreq));
            frame.harmonicLevelsDb.push_back(hDb);
            frame.harmonicRelativeDb.push_back(hDb - frame.fundamentalLevelDb);
        }

        // Exact THD % and THD dB calculation
        const double safeFundPower = std::max(1e-20, fundPower);
        const double thdRatio = std::sqrt(sumHarmPower / safeFundPower);
        frame.thdPercent = static_cast<float>(thdRatio * 100.0);
        frame.thdDb = static_cast<float>(20.0 * std::log10(std::max(1e-8, thdRatio)));

        // Exact THD+N % and THD+N dB calculation
        const double noiseAndHarmonics = std::max(0.0, totalPower - fundPower);
        const double thdnRatio = std::sqrt(noiseAndHarmonics / safeFundPower);
        frame.thdPlusNoisePercent = static_cast<float>(thdnRatio * 100.0);
        frame.thdPlusNoiseDb = static_cast<float>(20.0 * std::log10(std::max(1e-8, thdnRatio)));

        frame.hasData = true;
    }

private:
    std::size_t fftSize_ = 4096;
    double sampleRate_ = 48000.0;
    double coherentGain_ = 1.0;
    double enbwBins_ = 1.0;
    FftEngine fft_;
    std::vector<double> window_;
    std::vector<double> windowed_;
    std::vector<std::complex<double>> spec_;
    std::vector<double> binPower_;
};

} // namespace dsp
