#include "AnalysisWorker.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

namespace plugin {

AnalysisWorker::AnalysisWorker()
    : juce::Thread("DSPAnalysisWorker") {
    dsp::TransferFunctionConfig initial;
    storePendingConfigFields(initial);
    engine_.configure(initial);
    dynamicsEngine_.prepare(initial.sampleRate);
    dynamicsEngine_.setHoldTrigger(holdDynamics_.load(std::memory_order_relaxed));
    harmonicEngine_.prepare(initial.fftSize, initial.sampleRate);

    const std::size_t hop = std::max<std::size_t>(1, engine_.hopSize());
    refSlideBuf_.assign(initial.fftSize, 0.0);
    measSlideBuf_.assign(initial.fftSize, 0.0);
    hopScratchRef_.assign(hop, 0.0);
    hopScratchMeas_.assign(hop, 0.0);
}

AnalysisWorker::~AnalysisWorker() {
    running_.store(false, std::memory_order_release);
    signalThreadShouldExit();
    stopThread(2000);
}

void AnalysisWorker::storePendingConfigFields(const dsp::TransferFunctionConfig& cfg) noexcept {
    pendingSampleRate_.store(cfg.sampleRate, std::memory_order_relaxed);
    pendingFftSize_.store(cfg.fftSize, std::memory_order_relaxed);
    pendingWindowType_.store(static_cast<int>(cfg.windowType), std::memory_order_relaxed);
    pendingAveragingMode_.store(static_cast<int>(cfg.averagingMode), std::memory_order_relaxed);
    pendingExponentialAlpha_.store(cfg.exponentialAlpha, std::memory_order_relaxed);
    pendingLinearAverageCount_.store(cfg.linearAverageCount, std::memory_order_relaxed);
    pendingHopFraction_.store(cfg.hopFraction, std::memory_order_relaxed);
    pendingSmoothingMode_.store(static_cast<int>(cfg.smoothingMode), std::memory_order_relaxed);
    pendingDelayCompSamples_.store(cfg.delayCompensationSamples, std::memory_order_relaxed);
}

void AnalysisWorker::prepare(double sampleRate, std::size_t maxBlockSize) {
    const double safeSampleRate = (std::isfinite(sampleRate) && sampleRate > 1000.0) ? sampleRate : 48000.0;
    const std::size_t minCap = std::max<std::size_t>(262144, maxBlockSize * 16);
    if (refRing_.capacity() < minCap) {
        if (isThreadRunning()) {
            running_.store(false, std::memory_order_release);
            signalThreadShouldExit();
            stopThread(2000);
        }
        refRing_.resize(minCap);
        measRing_.resize(minCap);
    }

    pendingSampleRate_.store(safeSampleRate, std::memory_order_relaxed);
    configDirty_.store(true, std::memory_order_release);
    buffersResetRequested_.store(true, std::memory_order_release);

    if (!isThreadRunning()) {
        running_.store(true, std::memory_order_release);
        startThread(juce::Thread::Priority::normal);
    }
}

void AnalysisWorker::requestConfigUpdate(const dsp::TransferFunctionConfig& newConfig) noexcept {
    storePendingConfigFields(newConfig);
    configDirty_.store(true, std::memory_order_release);
}

void AnalysisWorker::requestResetAveraging() noexcept {
    resetRequested_.store(true, std::memory_order_release);
}

void AnalysisWorker::requestRetriggerDynamics() noexcept {
    retriggerDynamicsRequested_.store(true, std::memory_order_release);
}

void AnalysisWorker::setHoldDynamics(bool hold) noexcept {
    holdDynamics_.store(hold, std::memory_order_relaxed);
}

void AnalysisWorker::pushAudioBlock(const double* refSamples,
                                    const double* measSamples,
                                    std::size_t numSamples) noexcept {
    if (numSamples == 0) {
        return;
    }
    // Keep both ring buffers synchronized by pushing the minimum free space available in both
    const std::size_t availRef = refRing_.availableToWrite();
    const std::size_t availMeas = measRing_.availableToWrite();
    const std::size_t canWrite = std::min({numSamples, availRef, availMeas});

    if (canWrite > 0) {
        refRing_.push(refSamples, canWrite);
        measRing_.push(measSamples, canWrite);
    }
}

bool AnalysisWorker::fetchLatestFrame(dsp::TransferFunctionFrame& outFrame) {
    if (tripleBuffer_.fetchLatest()) {
        outFrame = tripleBuffer_.getReadBuffer();
        return true;
    }
    return false;
}

void AnalysisWorker::applyPendingConfig() {
    if (buffersResetRequested_.exchange(false, std::memory_order_acq_rel)) {
        refRing_.reset();
        measRing_.reset();
        std::fill(refSlideBuf_.begin(), refSlideBuf_.end(), 0.0);
        std::fill(measSlideBuf_.begin(), measSlideBuf_.end(), 0.0);
        dynamicsEngine_.reset();
    }

    if (configDirty_.exchange(false, std::memory_order_acq_rel)) {
        dsp::TransferFunctionConfig cfg;
        cfg.sampleRate = pendingSampleRate_.load(std::memory_order_relaxed);
        cfg.fftSize = pendingFftSize_.load(std::memory_order_relaxed);
        cfg.windowType = static_cast<dsp::WindowType>(pendingWindowType_.load(std::memory_order_relaxed));
        cfg.averagingMode = static_cast<dsp::AveragingMode>(pendingAveragingMode_.load(std::memory_order_relaxed));
        cfg.exponentialAlpha = pendingExponentialAlpha_.load(std::memory_order_relaxed);
        cfg.linearAverageCount = pendingLinearAverageCount_.load(std::memory_order_relaxed);
        cfg.hopFraction = pendingHopFraction_.load(std::memory_order_relaxed);
        cfg.smoothingMode = static_cast<dsp::SmoothingMode>(pendingSmoothingMode_.load(std::memory_order_relaxed));
        cfg.delayCompensationSamples = pendingDelayCompSamples_.load(std::memory_order_relaxed);

        const bool fftSizeChanged = (cfg.fftSize != engine_.config().fftSize);
        const bool sampleRateChanged = (std::abs(cfg.sampleRate - engine_.config().sampleRate) > 1e-3);
        engine_.configure(cfg);

        if (sampleRateChanged) {
            dynamicsEngine_.prepare(cfg.sampleRate);
            dynamicsEngine_.setHoldTrigger(holdDynamics_.load(std::memory_order_relaxed));
        }
        if (fftSizeChanged || sampleRateChanged) {
            harmonicEngine_.prepare(engine_.config().fftSize, cfg.sampleRate);
        }

        if (fftSizeChanged || refSlideBuf_.size() != engine_.config().fftSize) {
            refSlideBuf_.assign(engine_.config().fftSize, 0.0);
            measSlideBuf_.assign(engine_.config().fftSize, 0.0);
        }
        const std::size_t hop = std::max<std::size_t>(1, engine_.hopSize());
        hopScratchRef_.assign(hop, 0.0);
        hopScratchMeas_.assign(hop, 0.0);
    }

    if (resetRequested_.exchange(false, std::memory_order_acq_rel)) {
        engine_.resetAveraging();
        dynamicsEngine_.reset();
    }

    if (retriggerDynamicsRequested_.exchange(false, std::memory_order_acq_rel)) {
        dynamicsEngine_.armRetrigger();
    }
}

void AnalysisWorker::run() {
    while (!threadShouldExit() && running_.load(std::memory_order_acquire)) {
        applyPendingConfig();

        const std::size_t hop = std::max<std::size_t>(1, engine_.hopSize());
        const std::size_t fftSize = engine_.config().fftSize;

        if (refRing_.availableToRead() < hop || measRing_.availableToRead() < hop) {
            if (!threadShouldExit() && running_.load(std::memory_order_acquire)) {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            continue;
        }

        // Process all ready hops immediately without sleeping
        while (!threadShouldExit() && running_.load(std::memory_order_acquire)) {
            if (configDirty_.load(std::memory_order_acquire) ||
                buffersResetRequested_.load(std::memory_order_acquire) ||
                resetRequested_.load(std::memory_order_acquire) ||
                retriggerDynamicsRequested_.load(std::memory_order_acquire)) {
                break;
            }

            if (refRing_.availableToRead() < hop || measRing_.availableToRead() < hop) {
                break;
            }

            refRing_.pop(hopScratchRef_.data(), hop);
            measRing_.pop(hopScratchMeas_.data(), hop);

            for (std::size_t i = 0; i < hop; ++i) {
                if (!std::isfinite(hopScratchRef_[i])) {
                    hopScratchRef_[i] = 0.0;
                }
                if (!std::isfinite(hopScratchMeas_[i])) {
                    hopScratchMeas_[i] = 0.0;
                }
            }

            // Shift sliding window left by `hop` and append new `hop` samples
            if (hop < fftSize) {
                const std::size_t keep = fftSize - hop;
                std::memmove(refSlideBuf_.data(), refSlideBuf_.data() + hop, keep * sizeof(double));
                std::memmove(measSlideBuf_.data(), measSlideBuf_.data() + hop, keep * sizeof(double));
                std::memcpy(refSlideBuf_.data() + keep, hopScratchRef_.data(), hop * sizeof(double));
                std::memcpy(measSlideBuf_.data() + keep, hopScratchMeas_.data(), hop * sizeof(double));
            } else {
                std::memcpy(refSlideBuf_.data(), hopScratchRef_.data() + (hop - fftSize), fftSize * sizeof(double));
                std::memcpy(measSlideBuf_.data(), hopScratchMeas_.data() + (hop - fftSize), fftSize * sizeof(double));
            }

            auto& writeFrame = tripleBuffer_.getWriteBuffer();
            engine_.processFrame(refSlideBuf_.data(), measSlideBuf_.data(), writeFrame);
            dynamicsEngine_.setHoldTrigger(holdDynamics_.load(std::memory_order_relaxed));
            dynamicsEngine_.processBlock(hopScratchRef_.data(), hopScratchMeas_.data(), hop, writeFrame.dynamicsFrame);
            harmonicEngine_.processBlock(measSlideBuf_.data(), fftSize, writeFrame.harmonicFrame);
            tripleBuffer_.publish();
        }
    }
}

} // namespace plugin
