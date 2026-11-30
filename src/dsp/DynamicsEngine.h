#pragma once

#include <vector>
#include <array>
#include <cmath>
#include <cstddef>
#include <algorithm>

namespace dsp {

struct DynamicsFrame {
    // 1. Static Ramp / I-O Transfer Curve (-60 to 0 dBFS)
    std::vector<float> inputLevelsDb;
    std::vector<float> outputLevelsDb;
    float estimatedThresholdDb = 0.0f;
    float estimatedRatio = 1.0f;
    float estimatedKneeDb = 0.0f;
    float estimatedMakeupDb = 0.0f;
    bool hasData = false;

    // 2. Time-Domain Envelope & Gain Reduction Scope (0 .. 600 ms @ 1 ms resolution)
    std::vector<float> scopeTimeMs;
    std::vector<float> liveInputDb;
    std::vector<float> liveOutputDb;
    std::vector<float> liveGrDb;

    // Triggered Step / Transient Capture for automatic Attack & Release measurement
    bool hasTriggeredCapture = false;
    std::vector<float> capInputDb;
    std::vector<float> capOutputDb;
    std::vector<float> capGrDb;
    float stepOnsetMs = 50.0f;
    float attackEndMs = -1.0f;
    float releaseOnsetMs = -1.0f;
    float releaseEndMs = -1.0f;
    float attackTimeMs = 0.0f;
    float releaseTimeMs = 0.0f;
    float maxGrDb = 0.0f;

    // 3. Crest Factor Telemetry (Peak-to-RMS dB comparison)
    bool hasCrest = false;
    float crestInDb = 0.0f;
    float crestOutDb = 0.0f;
    float crestDeltaDb = 0.0f;
};

/**
 * High-Precision Laboratory-Grade Dynamics Engine:
 *   1. Static I/O Transfer Curve (-60..0 dBFS) with Threshold, Ratio, and Auto-Null Makeup estimation.
 *   2. 1-ms resolution Envelope & Gain Reduction Scope (600 ms window) with automatic Step/Transient Trigger
 *      that measures 63.2% (1 - 1/e) Attack (ms) and Release (ms) time constants.
 *   3. Real-time Input vs. Output Crest Factor (Peak-to-RMS dB) tracking.
 */
class DynamicsEngine {
public:
    static constexpr std::size_t kScopePoints = 600;   // 600 ms @ 1 ms/pt
    static constexpr std::size_t kPreTriggerPts = 50;  // 50 ms lead-in before transient onset

    DynamicsEngine() {
        prepare(48000.0);
    }

    void prepare(double sampleRate) {
        sampleRate_ = (std::isfinite(sampleRate) && sampleRate > 1000.0) ? sampleRate : 48000.0;
        samplesPerMs_ = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(sampleRate_ * 0.001)));

        const double dt = 1.0 / sampleRate_;
        // Match amplitude decay time constants (tau = 300 ms): since rms = sqrt(rmsSq), rmsSq uses tau/2 = 150 ms
        crestRmsAlpha_ = static_cast<float>(1.0 - std::exp(-2.0 * dt / 0.300));
        crestPeakDecay_ = static_cast<float>(std::exp(-dt / 0.300));

        ringInDb_.assign(kScopePoints, -90.0f);
        ringOutDb_.assign(kScopePoints, -90.0f);
        ringGrDb_.assign(kScopePoints, 0.0f);

        capInDb_.assign(kScopePoints, -90.0f);
        capOutDb_.assign(kScopePoints, -90.0f);
        capGrDb_.assign(kScopePoints, 0.0f);

        stageInDb_.assign(kScopePoints, -90.0f);
        stageOutDb_.assign(kScopePoints, -90.0f);
        stageGrDb_.assign(kScopePoints, 0.0f);

        reset();
    }

    void reset() noexcept {
        envIn_ = 0.0f;
        envOut_ = 0.0f;
        binsIn_.assign(60, -120.0f);
        binsOut_.assign(60, -120.0f);
        binsCounts_.assign(60, 0);
        lastMakeupDb_ = 0.0f;

        msSampleCount_ = 0;
        msSumSqIn_ = 0.0;
        msSumSqOut_ = 0.0;
        smoothEnvIn_ = 0.0f;
        smoothEnvOut_ = 0.0f;

        std::fill(ringInDb_.begin(), ringInDb_.end(), -90.0f);
        std::fill(ringOutDb_.begin(), ringOutDb_.end(), -90.0f);
        std::fill(ringGrDb_.begin(), ringGrDb_.end(), 0.0f);
        std::fill(stageInDb_.begin(), stageInDb_.end(), -90.0f);
        std::fill(stageOutDb_.begin(), stageOutDb_.end(), -90.0f);
        std::fill(stageGrDb_.begin(), stageGrDb_.end(), 0.0f);
        ringWritePos_ = 0;
        totalMsTicks_ = 0;

        isCapturing_ = false;
        hasCapture_ = false;
        retriggerArmed_ = true;
        capWriteIdx_ = 0;
        bestCapturedGrDrop_ = 0.0f;
        attackEndMs_ = -1.0f;
        releaseOnsetMs_ = -1.0f;
        releaseEndMs_ = -1.0f;
        attackTimeMs_ = 0.0f;
        releaseTimeMs_ = 0.0f;
        maxGrDb_ = 0.0f;

        rmsInSq_ = 0.0f;
        rmsOutSq_ = 0.0f;
        peakIn_ = 0.0f;
        peakOut_ = 0.0f;
    }

    void setHoldTrigger(bool hold) noexcept {
        holdTrigger_ = hold;
    }

    [[nodiscard]] bool getHoldTrigger() const noexcept {
        return holdTrigger_;
    }

    void armRetrigger() noexcept {
        isCapturing_ = false;
        hasCapture_ = false;
        retriggerArmed_ = true;
        bestCapturedGrDrop_ = 0.0f;
        attackEndMs_ = -1.0f;
        releaseOnsetMs_ = -1.0f;
        releaseEndMs_ = -1.0f;
        attackTimeMs_ = 0.0f;
        releaseTimeMs_ = 0.0f;
        maxGrDb_ = 0.0f;
    }

    void processBlock(const double* ref, const double* meas, std::size_t numSamples, DynamicsFrame& frame) {
        if (!ref || !meas || numSamples == 0) return;

        if (binsIn_.size() != 60 || ringInDb_.size() != kScopePoints || stageInDb_.size() != kScopePoints) {
            prepare(sampleRate_);
        }

        const float alphaAttack = 0.05f;
        const float alphaRelease = 0.002f;

        for (std::size_t i = 0; i < numSamples; ++i) {
            float inVal = std::isfinite(ref[i]) ? static_cast<float>(ref[i]) : 0.0f;
            if (!std::isfinite(inVal) || std::abs(inVal) < 1e-20f) {
                inVal = 0.0f;
            } else {
                inVal = std::clamp(inVal, -1e6f, 1e6f);
            }

            float outVal = std::isfinite(meas[i]) ? static_cast<float>(meas[i]) : 0.0f;
            if (!std::isfinite(outVal) || std::abs(outVal) < 1e-20f) {
                outVal = 0.0f;
            } else {
                outVal = std::clamp(outVal, -1e6f, 1e6f);
            }

            const float inAbs = std::abs(inVal);
            const float outAbs = std::abs(outVal);

            // A) Static Ramp Follower & Histogram Binning (-60..0 dBFS)
            envIn_ += (inAbs > envIn_ ? alphaAttack : alphaRelease) * (inAbs - envIn_);
            envOut_ += (outAbs > envOut_ ? alphaAttack : alphaRelease) * (outAbs - envOut_);
            if (envIn_ < 1e-20f) envIn_ = 0.0f;
            if (envOut_ < 1e-20f) envOut_ = 0.0f;

            if ((i & 31) == 0 && envIn_ > 1e-4f && envOut_ > 1e-5f) {
                const float inDb = 20.0f * std::log10(envIn_);
                const float outDb = 20.0f * std::log10(envOut_);

                if (inDb >= -60.0f && inDb <= 0.0f) {
                    const int binIdx = std::clamp(static_cast<int>(inDb + 60.0f), 0, 59);
                    const int count = binsCounts_[binIdx];
                    if (count == 0) {
                        binsIn_[binIdx] = inDb;
                        binsOut_[binIdx] = outDb;
                    } else {
                        binsIn_[binIdx] = 0.9f * binsIn_[binIdx] + 0.1f * inDb;
                        binsOut_[binIdx] = 0.9f * binsOut_[binIdx] + 0.1f * outDb;
                    }
                    binsCounts_[binIdx] = std::min(count + 1, 1000);
                }
            }

            // B) Crest Factor Leaky Peak & RMS Trackers
            rmsInSq_ += crestRmsAlpha_ * (inVal * inVal - rmsInSq_);
            rmsOutSq_ += crestRmsAlpha_ * (outVal * outVal - rmsOutSq_);
            if (rmsInSq_ < 1e-30f) rmsInSq_ = 0.0f;
            if (rmsOutSq_ < 1e-30f) rmsOutSq_ = 0.0f;

            peakIn_ = std::max(inAbs, peakIn_ * crestPeakDecay_);
            peakOut_ = std::max(outAbs, peakOut_ * crestPeakDecay_);
            if (peakIn_ < 1e-20f) peakIn_ = 0.0f;
            if (peakOut_ < 1e-20f) peakOut_ = 0.0f;

            // C) 1-ms Resolution Envelope Accumulator for Attack/Release Scope
            msSumSqIn_ += static_cast<double>(inVal) * static_cast<double>(inVal);
            msSumSqOut_ += static_cast<double>(outVal) * static_cast<double>(outVal);
            ++msSampleCount_;

            if (msSampleCount_ >= samplesPerMs_) {
                // Equivalent sine peak amplitude = sqrt(2 * meanSquare), ripple-free at >= 500 Hz
                const float instIn = static_cast<float>(std::sqrt(2.0 * msSumSqIn_ / static_cast<double>(msSampleCount_)));
                const float instOut = static_cast<float>(std::sqrt(2.0 * msSumSqOut_ / static_cast<double>(msSampleCount_)));
                msSampleCount_ = 0;
                msSumSqIn_ = 0.0;
                msSumSqOut_ = 0.0;

                // Light 1.5-ms smoothing to suppress sub-250 Hz carrier ripple while keeping 1.5 ms edge accuracy
                constexpr float kSmoothUp = 0.72f;
                constexpr float kSmoothDown = 0.52f;
                smoothEnvIn_ += (instIn > smoothEnvIn_ ? kSmoothUp : kSmoothDown) * (instIn - smoothEnvIn_);
                smoothEnvOut_ += (instOut > smoothEnvOut_ ? kSmoothUp : kSmoothDown) * (instOut - smoothEnvOut_);
                if (smoothEnvIn_ < 1e-20f) smoothEnvIn_ = 0.0f;
                if (smoothEnvOut_ < 1e-20f) smoothEnvOut_ = 0.0f;

                pushMsTick(smoothEnvIn_, smoothEnvOut_);
            }
        }

        // Export Static Ramp Curve, Threshold, Ratio, and Auto-Null Makeup Offset
        frame.inputLevelsDb.clear();
        frame.outputLevelsDb.clear();

        for (int i = 0; i < 60; ++i) {
            if (binsCounts_[i] >= 2) {
                frame.inputLevelsDb.push_back(binsIn_[i]);
                frame.outputLevelsDb.push_back(binsOut_[i]);
            }
        }

        if (frame.inputLevelsDb.size() >= 6) {
            frame.hasData = true;

            float bestThreshold = frame.inputLevelsDb[frame.inputLevelsDb.size() / 2];
            float bestRatio = 1.0f;

            for (std::size_t split = 2; split + 2 < frame.inputLevelsDb.size(); ++split) {
                const float inSplit = frame.inputLevelsDb[split];
                const float outSplit = frame.outputLevelsDb[split];
                const float topIn = frame.inputLevelsDb.back();
                const float topOut = frame.outputLevelsDb.back();

                const float deltaIn = topIn - inSplit;
                const float deltaOut = topOut - outSplit;

                if (deltaIn > 3.0f && deltaOut > 0.05f) {
                    const float ratio = deltaIn / deltaOut;
                    if (ratio > bestRatio) {
                        bestRatio = ratio;
                        bestThreshold = inSplit;
                    }
                }
            }

            frame.estimatedRatio = std::clamp(bestRatio, 1.0f, 30.0f);
            frame.estimatedThresholdDb = bestThreshold;

            // Estimate uncompressed linear Makeup Gain below threshold
            double makeupSum = 0.0;
            int makeupCount = 0;
            const float linearCeiling = (frame.estimatedRatio > 1.25f)
                ? (frame.estimatedThresholdDb - 1.5f)
                : frame.inputLevelsDb[frame.inputLevelsDb.size() / 2];

            for (std::size_t k = 0; k < frame.inputLevelsDb.size(); ++k) {
                if (frame.inputLevelsDb[k] <= linearCeiling) {
                    makeupSum += static_cast<double>(frame.outputLevelsDb[k] - frame.inputLevelsDb[k]);
                    ++makeupCount;
                }
            }
            if (makeupCount == 0) {
                makeupSum = static_cast<double>(frame.outputLevelsDb.front() - frame.inputLevelsDb.front());
                makeupCount = 1;
            }
            lastMakeupDb_ = std::clamp(static_cast<float>(makeupSum / makeupCount), -36.0f, 36.0f);
            frame.estimatedMakeupDb = lastMakeupDb_;
        } else {
            frame.estimatedMakeupDb = lastMakeupDb_;
        }

        // Export Live 600-ms Scope
        frame.scopeTimeMs.resize(kScopePoints);
        frame.liveInputDb.resize(kScopePoints);
        frame.liveOutputDb.resize(kScopePoints);
        frame.liveGrDb.resize(kScopePoints);

        for (std::size_t t = 0; t < kScopePoints; ++t) {
            const std::size_t idx = (ringWritePos_ + t) % kScopePoints;
            frame.scopeTimeMs[t] = static_cast<float>(t);
            frame.liveInputDb[t] = ringInDb_[idx];
            frame.liveOutputDb[t] = ringOutDb_[idx];
            frame.liveGrDb[t] = ringGrDb_[idx];
        }

        // Export Triggered Step / Transient Capture
        frame.hasTriggeredCapture = hasCapture_;
        if (hasCapture_) {
            frame.capInputDb = capInDb_;
            frame.capOutputDb = capOutDb_;
            frame.capGrDb = capGrDb_;
            frame.stepOnsetMs = static_cast<float>(kPreTriggerPts);
            frame.attackEndMs = attackEndMs_;
            frame.releaseOnsetMs = releaseOnsetMs_;
            frame.releaseEndMs = releaseEndMs_;
            frame.attackTimeMs = attackTimeMs_;
            frame.releaseTimeMs = releaseTimeMs_;
            frame.maxGrDb = maxGrDb_;
        }

        // Export Crest Factor Telemetry
        const float rmsIn = std::sqrt(std::max(0.0f, rmsInSq_));
        const float rmsOut = std::sqrt(std::max(0.0f, rmsOutSq_));
        if (rmsIn > 1e-4f && rmsOut > 1e-5f) {
            frame.hasCrest = true;
            const float effPeakIn = std::max(peakIn_, rmsIn);
            const float effPeakOut = std::max(peakOut_, rmsOut);
            frame.crestInDb = 20.0f * std::log10(effPeakIn / rmsIn);
            frame.crestOutDb = 20.0f * std::log10(effPeakOut / rmsOut);
            frame.crestDeltaDb = frame.crestOutDb - frame.crestInDb;
        } else {
            frame.hasCrest = false;
        }
    }

private:
    void pushMsTick(float linIn, float linOut) noexcept {
        const float inDb = (linIn > 1e-5f) ? 20.0f * std::log10(linIn) : -90.0f;
        const float outDb = (linOut > 1e-5f) ? 20.0f * std::log10(linOut) : -90.0f;
        const float grDb = (inDb > -55.0f && outDb > -75.0f)
            ? std::clamp(outDb - inDb - lastMakeupDb_, -36.0f, 12.0f)
            : 0.0f;

        // Pre-trigger baseline average over [t - 35 ms .. t - 10 ms]
        float preSum = 0.0f;
        int preCnt = 0;
        if (totalMsTicks_ >= kPreTriggerPts) {
            for (std::size_t back = 10; back <= 35; ++back) {
                const std::size_t idx = (ringWritePos_ + kScopePoints - back) % kScopePoints;
                preSum += ringInDb_[idx];
                ++preCnt;
            }
        }
        const float preBaseDb = (preCnt > 0) ? (preSum / static_cast<float>(preCnt)) : -90.0f;

        // Check for upward step / transient onset (>= +4.5 dB jump above pre-baseline and >= -38 dBFS)
        const bool canTrigger = !holdTrigger_ || !hasCapture_ || retriggerArmed_;
        if (!isCapturing_ && canTrigger && totalMsTicks_ >= kPreTriggerPts) {
            if ((inDb - preBaseDb) >= 4.5f && inDb >= -38.0f) {
                isCapturing_ = true;
                capWriteIdx_ = kPreTriggerPts;
                stepPeakInDb_ = inDb;

                // Copy 50-ms pre-trigger lead-in from circular buffer into staging buffer
                for (std::size_t p = 0; p < kPreTriggerPts; ++p) {
                    const std::size_t src = (ringWritePos_ + kScopePoints - kPreTriggerPts + p) % kScopePoints;
                    stageInDb_[p] = ringInDb_[src];
                    stageOutDb_[p] = ringOutDb_[src];
                    stageGrDb_[p] = ringGrDb_[src];
                }
            }
        }

        // Write current tick into rolling ring buffer
        ringInDb_[ringWritePos_] = inDb;
        ringOutDb_[ringWritePos_] = outDb;
        ringGrDb_[ringWritePos_] = grDb;
        ringWritePos_ = (ringWritePos_ + 1) % kScopePoints;
        ++totalMsTicks_;

        // Append to active staged step capture if running
        if (isCapturing_) {
            if (holdTrigger_ && hasCapture_ && !retriggerArmed_) {
                isCapturing_ = false;
            } else {
                if (capWriteIdx_ < kScopePoints) {
                    stageInDb_[capWriteIdx_] = inDb;
                    stageOutDb_[capWriteIdx_] = outDb;
                    stageGrDb_[capWriteIdx_] = grDb;
                    if (capWriteIdx_ < kPreTriggerPts + 150) {
                        stepPeakInDb_ = std::max(stepPeakInDb_, inDb);
                    }
                    ++capWriteIdx_;
                }

                if (capWriteIdx_ >= kScopePoints) {
                    isCapturing_ = false;
                    analyzeCapturedWindow();
                }
            }
        }
    }

    void analyzeCapturedWindow() noexcept {
        if (holdTrigger_ && hasCapture_ && !retriggerArmed_) {
            return;
        }

        // Estimate pre-step uncompressed gain offset directly from lead-in [15..44 ms] if active, else lastMakeupDb_
        float grBaseSum = 0.0f;
        int grBaseCnt = 0;
        for (std::size_t k = 15; k < kPreTriggerPts - 4; ++k) {
            if (stageInDb_[k] > -52.0f) {
                grBaseSum += (stageOutDb_[k] - stageInDb_[k]);
                ++grBaseCnt;
            }
        }
        const float refGainOffset = (grBaseCnt > 0) ? (grBaseSum / static_cast<float>(grBaseCnt)) : lastMakeupDb_;

        // Re-normalize staged GR curve relative to pre-step linear gain offset so GR starts cleanly at 0 dB
        for (std::size_t k = 0; k < kScopePoints; ++k) {
            if (stageInDb_[k] > -55.0f && stageOutDb_[k] > -75.0f) {
                stageGrDb_[k] = std::clamp(stageOutDb_[k] - stageInDb_[k] - refGainOffset, -36.0f, 12.0f);
            } else {
                stageGrDb_[k] = 0.0f;
            }
        }

        // Locate end of high-level burst (where input drops >= 4.5 dB below stepPeakInDb_)
        std::size_t stepDownIdx = kScopePoints - 1;
        for (std::size_t k = kPreTriggerPts + 8; k < kScopePoints; ++k) {
            if (stageInDb_[k] <= stepPeakInDb_ - 4.5f) {
                stepDownIdx = k;
                break;
            }
        }

        // Peak gain reduction within the active burst [kPreTriggerPts .. stepDownIdx]
        float minGr = 0.0f;
        std::size_t minGrIdx = kPreTriggerPts;
        for (std::size_t k = kPreTriggerPts; k <= stepDownIdx; ++k) {
            if (stageGrDb_[k] < minGr) {
                minGr = stageGrDb_[k];
                minGrIdx = k;
            }
        }

        // Only commit capture if a valid step burst (>= 0.5 dB gain reduction) occurred
        const float grDropAbs = std::abs(minGr);
        if (grDropAbs < 0.5f) {
            return;
        }

        std::copy(stageInDb_.begin(), stageInDb_.end(), capInDb_.begin());
        std::copy(stageOutDb_.begin(), stageOutDb_.end(), capOutDb_.begin());
        std::copy(stageGrDb_.begin(), stageGrDb_.end(), capGrDb_.begin());

        hasCapture_ = true;
        retriggerArmed_ = false;
        bestCapturedGrDrop_ = holdTrigger_ ? grDropAbs : std::max(bestCapturedGrDrop_ * 0.9f, grDropAbs);
        maxGrDb_ = minGr;

        // 1. Attack time (63.2% time constant from kPreTriggerPts to minGrIdx)
        attackEndMs_ = -1.0f;
        attackTimeMs_ = 0.0f;
        if (minGr <= -0.4f && minGrIdx > kPreTriggerPts) {
            const float targetAtk = 0.632f * minGr;
            for (std::size_t k = kPreTriggerPts; k <= minGrIdx; ++k) {
                if (capGrDb_[k] <= targetAtk) {
                    float interpIdx = static_cast<float>(k);
                    if (k > kPreTriggerPts) {
                        const float prev = capGrDb_[k - 1];
                        const float curr = capGrDb_[k];
                        const float denom = curr - prev;
                        if (std::abs(denom) > 1e-5f) {
                            interpIdx = static_cast<float>(k - 1) + std::clamp((targetAtk - prev) / denom, 0.0f, 1.0f);
                        }
                    }
                    attackEndMs_ = interpIdx;
                    attackTimeMs_ = std::max(0.1f, interpIdx - static_cast<float>(kPreTriggerPts));
                    break;
                }
            }
        }

        // 2. Release time (63.2% recovery after stepDownIdx)
        releaseOnsetMs_ = -1.0f;
        releaseEndMs_ = -1.0f;
        releaseTimeMs_ = 0.0f;
        if (stepDownIdx + 5 < kScopePoints) {
            const float grStart = capGrDb_[stepDownIdx];
            if (grStart <= -0.4f) {
                releaseOnsetMs_ = static_cast<float>(stepDownIdx);
                const float targetRel = grStart * (1.0f - 0.632f); // 63.2% recovery toward 0 dB
                for (std::size_t k = stepDownIdx + 1; k < kScopePoints; ++k) {
                    if (capInDb_[k] <= -54.0f) break; // Signal went completely silent; cannot observe gain recovery
                    if (capGrDb_[k] >= targetRel) {
                        const float prev = capGrDb_[k - 1];
                        const float curr = capGrDb_[k];
                        const float denom = curr - prev;
                        float interpIdx = static_cast<float>(k);
                        if (std::abs(denom) > 1e-5f) {
                            interpIdx = static_cast<float>(k - 1) + std::clamp((targetRel - prev) / denom, 0.0f, 1.0f);
                        }
                        releaseEndMs_ = interpIdx;
                        releaseTimeMs_ = std::max(0.5f, interpIdx - static_cast<float>(stepDownIdx));
                        break;
                    }
                }
            }
        }
    }

    double sampleRate_ = 48000.0;
    std::size_t samplesPerMs_ = 48;

    float envIn_ = 0.0f;
    float envOut_ = 0.0f;
    std::vector<float> binsIn_;
    std::vector<float> binsOut_;
    std::vector<int> binsCounts_;
    float lastMakeupDb_ = 0.0f;

    std::size_t msSampleCount_ = 0;
    double msSumSqIn_ = 0.0;
    double msSumSqOut_ = 0.0;
    float smoothEnvIn_ = 0.0f;
    float smoothEnvOut_ = 0.0f;

    std::vector<float> ringInDb_;
    std::vector<float> ringOutDb_;
    std::vector<float> ringGrDb_;
    std::size_t ringWritePos_ = 0;
    std::size_t totalMsTicks_ = 0;

    bool holdTrigger_ = true;
    bool isCapturing_ = false;
    bool hasCapture_ = false;
    bool retriggerArmed_ = true;
    std::size_t capWriteIdx_ = 0;
    float stepPeakInDb_ = -90.0f;
    float bestCapturedGrDrop_ = 0.0f;
    std::vector<float> capInDb_;
    std::vector<float> capOutDb_;
    std::vector<float> capGrDb_;
    std::vector<float> stageInDb_;
    std::vector<float> stageOutDb_;
    std::vector<float> stageGrDb_;

    float attackEndMs_ = -1.0f;
    float releaseOnsetMs_ = -1.0f;
    float releaseEndMs_ = -1.0f;
    float attackTimeMs_ = 0.0f;
    float releaseTimeMs_ = 0.0f;
    float maxGrDb_ = 0.0f;

    float crestRmsAlpha_ = 0.0001f;
    float crestPeakDecay_ = 0.9999f;
    float rmsInSq_ = 0.0f;
    float rmsOutSq_ = 0.0f;
    float peakIn_ = 0.0f;
    float peakOut_ = 0.0f;
};

} // namespace dsp
