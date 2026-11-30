#pragma once

#include "dsp/AnalysisTypes.h"
#include "dsp/RingBuffer.h"
#include "dsp/TransferFunctionEngine.h"
#include "dsp/TripleBuffer.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstddef>
#include <vector>

namespace plugin {

/**
 * Background analysis thread that consumes lock-free SPSC ring buffers
 * from the real-time audio callback and publishes TransferFunctionFrames
 * into a lock-free TripleBuffer for the GUI.
 */
class AnalysisWorker final : public juce::Thread {
public:
    AnalysisWorker();
    ~AnalysisWorker() override;

    void prepare(double sampleRate, std::size_t maxBlockSize);
    void requestConfigUpdate(const dsp::TransferFunctionConfig& newConfig) noexcept;
    void requestResetAveraging() noexcept;
    void requestRetriggerDynamics() noexcept;
    void setHoldDynamics(bool hold) noexcept;

    /**
     * Real-time safe push from audio thread.
     * Precondition: refSamples and measSamples have `numSamples` elements.
     */
    void pushAudioBlock(const double* refSamples, const double* measSamples, std::size_t numSamples) noexcept;

    /**
     * GUI thread: fetches latest completed frame if available.
     */
    bool fetchLatestFrame(dsp::TransferFunctionFrame& outFrame);

    void run() override;

private:
    static_assert(std::atomic<bool>::is_always_lock_free, "std::atomic<bool> must be lock-free");
    static_assert(std::atomic<int>::is_always_lock_free, "std::atomic<int> must be lock-free");
    static_assert(std::atomic<std::size_t>::is_always_lock_free, "std::atomic<size_t> must be lock-free");
    static_assert(std::atomic<double>::is_always_lock_free, "std::atomic<double> must be lock-free");

    void applyPendingConfig();
    void storePendingConfigFields(const dsp::TransferFunctionConfig& cfg) noexcept;

    dsp::RingBuffer<double> refRing_{262144};
    dsp::RingBuffer<double> measRing_{262144};

    dsp::TransferFunctionEngine engine_;
    dsp::DynamicsEngine dynamicsEngine_;
    dsp::HarmonicEngine harmonicEngine_;
    dsp::TripleBuffer<dsp::TransferFunctionFrame> tripleBuffer_;

    std::vector<double> refSlideBuf_;
    std::vector<double> measSlideBuf_;
    std::vector<double> hopScratchRef_;
    std::vector<double> hopScratchMeas_;

    // Lock-free atomic configuration fields (100% real-time safe for audio-thread parameterChanged)
    std::atomic<double> pendingSampleRate_{48000.0};
    std::atomic<std::size_t> pendingFftSize_{4096};
    std::atomic<int> pendingWindowType_{0};
    std::atomic<int> pendingAveragingMode_{0};
    std::atomic<double> pendingExponentialAlpha_{0.15};
    std::atomic<std::size_t> pendingLinearAverageCount_{16};
    std::atomic<double> pendingHopFraction_{0.25};
    std::atomic<int> pendingSmoothingMode_{0};
    std::atomic<double> pendingDelayCompSamples_{0.0};

    std::atomic<bool> configDirty_{false};
    std::atomic<bool> resetRequested_{false};
    std::atomic<bool> retriggerDynamicsRequested_{false};
    std::atomic<bool> buffersResetRequested_{false};
    std::atomic<bool> holdDynamics_{true};
    std::atomic<bool> running_{true};
};

} // namespace plugin
