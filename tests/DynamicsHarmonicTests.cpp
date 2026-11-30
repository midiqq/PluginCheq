#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "TestSystems.h"
#include "dsp/DynamicsEngine.h"
#include "dsp/HarmonicEngine.h"

#include <vector>
#include <cmath>

using Catch::Matchers::WithinAbs;

TEST_CASE("DynamicsEngine: Correctly detects compression curve, ratio, and makeup gain", "[dynamics]") {
    dsp::DynamicsEngine dyn;
    dyn.prepare(48000.0);

    constexpr std::size_t numSamples = 48000; // 1 second of audio
    constexpr double makeupGainLin = 1.58489319; // +4.0 dB makeup
    std::vector<double> ref(numSamples);
    std::vector<double> meas(numSamples);

    // Generate amplitude ramp from 0.001 (-60 dB) to 1.0 (0 dB)
    for (std::size_t i = 0; i < numSamples; ++i) {
        const double frac = static_cast<double>(i) / static_cast<double>(numSamples);
        const double amp = 0.001 + frac * 0.999;
        const double carrier = std::sin(2.0 * 3.141592653589793 * 1000.0 * i / 48000.0);
        ref[i] = carrier * amp;

        // Apply 4:1 compressor above -12 dB (amp ~ 0.251) + 4 dB linear makeup gain
        double outAmp = amp;
        constexpr double thresh = 0.2511886; // -12 dB
        if (amp > thresh) {
            const double overDb = 20.0 * std::log10(amp / thresh);
            const double compOverDb = overDb / 4.0; // 4:1 ratio
            outAmp = thresh * std::pow(10.0, compOverDb / 20.0);
        }
        meas[i] = carrier * outAmp * makeupGainLin;
    }

    dsp::DynamicsFrame frame;
    dyn.processBlock(ref.data(), meas.data(), numSamples, frame);

    REQUIRE(frame.hasData);
    REQUIRE(frame.inputLevelsDb.size() >= 8);
    REQUIRE(frame.estimatedRatio > 1.5f);
    REQUIRE_THAT(frame.estimatedMakeupDb, WithinAbs(4.0, 0.8));
    REQUIRE(frame.hasCrest);
}

TEST_CASE("DynamicsEngine: Captures step transient and measures Attack & Release time constants", "[dynamics][scope]") {
    constexpr double fs = 48000.0;
    dsp::DynamicsEngine dyn;
    dyn.prepare(fs);

    // Total 750 ms:
    //   0..100 ms   : -30 dBFS steady pre-roll
    //   100..350 ms : -4 dBFS tone burst (250 ms loud phase)
    //   350..750 ms : -30 dBFS recovery (400 ms release phase)
    constexpr std::size_t totalSamples = static_cast<std::size_t>(0.750 * fs);
    std::vector<double> ref(totalSamples);
    std::vector<double> meas(totalSamples);

    const double ampQuiet = std::pow(10.0, -30.0 / 20.0);
    const double ampLoud  = std::pow(10.0, -4.0 / 20.0);

    // Simulated compressor applying -9 dB target GR during loud burst with tau_atk = 20 ms, tau_rel = 80 ms
    const double alphaAtk = 1.0 - std::exp(-1.0 / (fs * 0.020));
    const double alphaRel = 1.0 - std::exp(-1.0 / (fs * 0.080));
    double currentGrDb = 0.0;

    for (std::size_t i = 0; i < totalSamples; ++i) {
        const double tMs = (static_cast<double>(i) / fs) * 1000.0;
        const bool isLoud = (tMs >= 100.0 && tMs < 350.0);
        const double inAmp = isLoud ? ampLoud : ampQuiet;
        const double targetGrDb = isLoud ? -9.0 : 0.0;

        if (targetGrDb < currentGrDb) {
            currentGrDb += alphaAtk * (targetGrDb - currentGrDb);
        } else {
            currentGrDb += alphaRel * (targetGrDb - currentGrDb);
        }

        const double gainLin = std::pow(10.0, currentGrDb / 20.0);
        const double carrier = std::sin(2.0 * 3.141592653589793 * 1000.0 * static_cast<double>(i) / fs);
        ref[i] = carrier * inAmp;
        meas[i] = carrier * inAmp * gainLin;
    }

    dsp::DynamicsFrame frame;
    // Feed in realistic 1024-sample non-overlapping hops
    constexpr std::size_t hop = 1024;
    for (std::size_t offset = 0; offset < totalSamples; offset += hop) {
        const std::size_t n = std::min(hop, totalSamples - offset);
        dyn.processBlock(ref.data() + offset, meas.data() + offset, n, frame);
    }

    REQUIRE(frame.hasTriggeredCapture);
    REQUIRE(frame.capGrDb.size() == dsp::DynamicsEngine::kScopePoints);
    REQUIRE_THAT(frame.maxGrDb, WithinAbs(-9.0, 1.0));
    REQUIRE_THAT(frame.attackTimeMs, WithinAbs(20.0, 6.0));
    REQUIRE_THAT(frame.releaseTimeMs, WithinAbs(80.0, 14.0));
    REQUIRE(frame.hasCrest);

    // Verify Hold Trigger locks captured step against subsequent transients until re-armed
    dyn.setHoldTrigger(true);
    const float lockedAtkMs = frame.attackTimeMs;
    const float lockedGrDb = frame.maxGrDb;
    for (std::size_t offset = 0; offset < totalSamples; offset += hop) {
        const std::size_t n = std::min(hop, totalSamples - offset);
        // Feed a different (-3 dB GR) burst; held capture must NOT be overwritten
        std::vector<double> mildMeas(n);
        for (std::size_t k = 0; k < n; ++k) {
            mildMeas[k] = ref[offset + k] * 0.70794578;
        }
        dyn.processBlock(ref.data() + offset, mildMeas.data(), n, frame);
    }
    REQUIRE(frame.hasTriggeredCapture);
    REQUIRE(frame.attackTimeMs == lockedAtkMs);
    REQUIRE(frame.maxGrDb == lockedGrDb);

    // Verify armRetrigger clears captured snapshot cleanly
    dyn.armRetrigger();
    dyn.processBlock(ref.data(), meas.data(), 512, frame);
    REQUIRE_FALSE(frame.hasTriggeredCapture);
}

TEST_CASE("HarmonicEngine: Accurately identifies sine fundamental and harmonic distortion", "[harmonics]") {
    dsp::HarmonicEngine harm;
    constexpr std::size_t fftSize = 4096;
    constexpr double fs = 48000.0;
    harm.prepare(fftSize, fs);

    // 1. Pure distortion-free 1 kHz sine must report ~0% THD and ~0% THD+N (verifies ENBW + main-lobe notch)
    std::vector<double> pureSine(fftSize);
    constexpr double twoPi = 6.28318530717958647692;
    for (std::size_t i = 0; i < fftSize; ++i) {
        pureSine[i] = std::sin(twoPi * 1000.0 * i / fs) * 0.5;
    }
    dsp::HarmonicFrame cleanFrame;
    harm.processBlock(pureSine.data(), fftSize, cleanFrame);
    REQUIRE(cleanFrame.hasData);
    REQUIRE(cleanFrame.thdPercent < 0.01f);
    REQUIRE(cleanFrame.thdPlusNoisePercent < 0.05f);

    // 2. 1 kHz fundamental at -6 dBFS + 2 kHz H2 at -26 dBFS (10% distortion / -20 dBc)
    std::vector<double> meas(fftSize);
    for (std::size_t i = 0; i < fftSize; ++i) {
        const double f1 = std::sin(twoPi * 1000.0 * i / fs) * 0.5; // -6 dBFS
        const double h2 = std::sin(twoPi * 2000.0 * i / fs) * 0.05; // -26 dBFS
        meas[i] = f1 + h2;
    }

    dsp::HarmonicFrame frame;
    harm.processBlock(meas.data(), fftSize, frame);

    REQUIRE(frame.hasData);
    REQUIRE_THAT(frame.fundamentalFreqHz, WithinAbs(1000.0, 5.0));
    REQUIRE_THAT(frame.fundamentalLevelDb, WithinAbs(-6.0, 0.5));
    REQUIRE_THAT(frame.thdPercent, WithinAbs(10.0, 0.5));
    REQUIRE_THAT(frame.thdPlusNoisePercent, WithinAbs(10.0, 0.5));
    REQUIRE(frame.harmonicRelativeDb.size() >= 1);
    REQUIRE_THAT(frame.harmonicRelativeDb[0], WithinAbs(-20.0, 1.0));
}
