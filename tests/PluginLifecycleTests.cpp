#include <catch2/catch_test_macros.hpp>

#include "plugin/PluginProcessor.h"
#include "ui/PluginEditor.h"

#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <thread>
#include <vector>

#if defined(_MSC_VER)
#include <malloc.h>
#endif

namespace {
thread_local bool gTrapAudioAllocations = false;
thread_local std::size_t gAudioAllocCount = 0;

struct ScopedJuceGuiInit {
    juce::ScopedJuceInitialiser_GUI init;
};

struct ScopedAudioAllocTrap {
    ScopedAudioAllocTrap() noexcept {
        gTrapAudioAllocations = true;
    }
    ~ScopedAudioAllocTrap() noexcept {
        gTrapAudioAllocations = false;
    }
};
} // namespace

// ==============================================================================
// Global Heap Allocation Trap for Real-Time Audio Callback Auditing
// ==============================================================================
void* operator new(std::size_t size) {
    if (gTrapAudioAllocations) {
        ++gAudioAllocCount;
    }
    if (void* ptr = std::malloc(size == 0 ? 1 : size)) {
        return ptr;
    }
    throw std::bad_alloc();
}

void* operator new[](std::size_t size) {
    if (gTrapAudioAllocations) {
        ++gAudioAllocCount;
    }
    if (void* ptr = std::malloc(size == 0 ? 1 : size)) {
        return ptr;
    }
    throw std::bad_alloc();
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    if (gTrapAudioAllocations) {
        ++gAudioAllocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    if (gTrapAudioAllocations) {
        ++gAudioAllocCount;
    }
    return std::malloc(size == 0 ? 1 : size);
}

void operator delete(void* ptr) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr, std::size_t) noexcept {
    std::free(ptr);
}

void operator delete(void* ptr, const std::nothrow_t&) noexcept {
    std::free(ptr);
}

void operator delete[](void* ptr, const std::nothrow_t&) noexcept {
    std::free(ptr);
}

void* operator new(std::size_t size, std::align_val_t al) {
    if (gTrapAudioAllocations) {
        ++gAudioAllocCount;
    }
#if defined(_MSC_VER)
    if (void* ptr = _aligned_malloc(size == 0 ? 1 : size, static_cast<std::size_t>(al))) {
        return ptr;
    }
#else
    const std::size_t align = static_cast<std::size_t>(al);
    const std::size_t allocSize = ((size == 0 ? 1 : size) + align - 1) & ~(align - 1);
    if (void* ptr = std::aligned_alloc(align, allocSize)) {
        return ptr;
    }
#endif
    throw std::bad_alloc();
}

void* operator new[](std::size_t size, std::align_val_t al) {
    return ::operator new(size, al);
}

void operator delete(void* ptr, std::align_val_t) noexcept {
#if defined(_MSC_VER)
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

void operator delete[](void* ptr, std::align_val_t al) noexcept {
    ::operator delete(ptr, al);
}

void operator delete(void* ptr, std::size_t, std::align_val_t al) noexcept {
    ::operator delete(ptr, al);
}

void operator delete[](void* ptr, std::size_t, std::align_val_t al) noexcept {
    ::operator delete(ptr, al);
}

// ==============================================================================
// Existing Lifecycle & InterPlugin Tests
// ==============================================================================
TEST_CASE("PluginLifecycle: Editor paint & hover before prepareToPlay, Ableton 4512 block re-prepare, and legacy XML restore", "[plugin][lifecycle]") {
    ScopedJuceGuiInit gui;

    auto proc = std::make_unique<plugin::DSPAnalysisProcessor>();

    // 1. Create Editor BEFORE prepareToPlay and paint empty/uninitialized frames safely
    std::unique_ptr<juce::AudioProcessorEditor> editor(proc->createEditor());
    REQUIRE(editor != nullptr);

    juce::Image canvas(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
    {
        juce::Graphics g(canvas);
        editor->paintEntireComponent(g, true);
    }

    // 2. Restore legacy state XML containing removed parameters (generatorType, generatorGainDb, routingMode=3)
    {
        juce::ValueTree legacyState("PARAMETERS");
        auto addParam = [&](const char* id, float val) {
            juce::ValueTree child("PARAM");
            child.setProperty("id", id, nullptr);
            child.setProperty("value", val, nullptr);
            legacyState.appendChild(child, nullptr);
        };
        addParam("routingMode", 3.0f); // Deleted InternalGenerator enum index
        addParam("generatorType", 2.0f);
        addParam("generatorGainDb", -12.0f);
        addParam("unwrapPhase", 1.0f);
        addParam("showH2", 1.0f);

        if (auto xml = legacyState.createXml()) {
            juce::MemoryBlock mb;
            juce::AudioProcessor::copyXmlToBinary(*xml, mb);
            proc->setStateInformation(mb.getData(), static_cast<int>(mb.getSize()));
        }
    }

    // 3. Ableton Live exact startup sequence: prepare(48000, 512) -> processBlock -> re-prepare(48000, 4512) -> large resize
    proc->prepareToPlay(48000.0, 512);

    juce::AudioBuffer<float> bufSmall(4, 512);
    bufSmall.clear();
    juce::MidiBuffer midi;
    proc->processBlock(bufSmall, midi);

    // Re-prepare with Ableton MME/DirectX 4512 buffer size while worker thread is already running
    proc->prepareToPlay(48000.0, 4512);

    std::atomic<bool> stopAudio{false};
    std::thread audioThread([&] {
        juce::AudioBuffer<float> buf(4, 4512);
        juce::MidiBuffer m;
        double phase = 0.0;
        while (!stopAudio.load(std::memory_order_relaxed)) {
            for (int ch = 0; ch < 4; ++ch) {
                float* ptr = buf.getWritePointer(ch);
                double p = phase;
                for (int i = 0; i < 4512; ++i) {
                    ptr[i] = static_cast<float>(0.5 * std::sin(p));
                    p += 2.0 * 3.141592653589793 * 1000.0 / 48000.0;
                }
            }
            phase += 0.37;
            proc->processBlock(buf, m);
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });

    // Pump GUI timer ticks, paints, and resize events concurrently with streaming audio
    auto* typedEd = dynamic_cast<ui::PluginEditor*>(editor.get());
    REQUIRE(typedEd != nullptr);
    for (int iter = 0; iter < 25; ++iter) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        if (auto* pMode = proc->apvts().getParameter(plugin::ParamID::coherenceMode)) {
            pMode->setValueNotifyingHost(pMode->convertTo0to1(static_cast<float>(iter % 3)));
        }
        if (auto* pThr = proc->apvts().getParameter(plugin::ParamID::coherenceThreshold)) {
            pThr->setValueNotifyingHost(pThr->convertTo0to1(0.20f * static_cast<float>(iter % 4)));
        }
        typedEd->tickForTesting();
        // Cycle across Linear, Dynamics (Ramp & Attack/Release), and Harmonics views
        const int viewSel = iter % 4;
        if (viewSel == 0) typedEd->setViewForTesting(0, 0);
        else if (viewSel == 1) typedEd->setViewForTesting(1, 0);
        else if (viewSel == 2) typedEd->setViewForTesting(1, 1);
        else typedEd->setViewForTesting(2, 0);

        if (iter == 10) {
            editor->setSize(1280, 800);
        }
        juce::Graphics g(canvas);
        editor->paintEntireComponent(g, true);
    }

    stopAudio.store(true, std::memory_order_relaxed);
    audioThread.join();

    // Test extreme re-prepare that forces ring buffer resize while worker thread is running
    proc->prepareToPlay(96000.0, 20000);

    editor.reset();
    proc->releaseResources();
    proc.reset();
}

TEST_CASE("PluginLifecycle: Dual-instance TapSender -> PluginTapBus streaming + Editor rendering", "[plugin][interplugin]") {
    ScopedJuceGuiInit gui;

    plugin::DSPAnalysisProcessor sender;
    plugin::DSPAnalysisProcessor receiver;

    // Configure sender = TapSender (index 2), receiver = PluginTapBus (index 1)
    if (auto* p = sender.apvts().getParameter(plugin::ParamID::routingMode)) {
        p->setValueNotifyingHost(p->convertTo0to1(2.0f));
    }
    if (auto* p = receiver.apvts().getParameter(plugin::ParamID::routingMode)) {
        p->setValueNotifyingHost(p->convertTo0to1(1.0f));
    }

    sender.prepareToPlay(48000.0, 1024);
    receiver.prepareToPlay(48000.0, 1024);

    std::unique_ptr<juce::AudioProcessorEditor> senderEd(sender.createEditor());
    std::unique_ptr<juce::AudioProcessorEditor> receiverEd(receiver.createEditor());

    juce::AudioBuffer<float> audio(2, 1024);
    juce::MidiBuffer midi;
    for (int block = 0; block < 16; ++block) {
        for (int i = 0; i < 1024; ++i) {
            const float s = 0.4f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(block * 1024 + i) / 48000.0f);
            audio.setSample(0, i, s);
            audio.setSample(1, i, s);
        }
        sender.processBlock(audio, midi);
        receiver.processBlock(audio, midi);
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(40));
    if (auto* se = dynamic_cast<ui::PluginEditor*>(senderEd.get())) se->tickForTesting();
    if (auto* re = dynamic_cast<ui::PluginEditor*>(receiverEd.get())) re->tickForTesting();

    juce::Image img(juce::Image::ARGB, receiverEd->getWidth(), receiverEd->getHeight(), true);
    {
        juce::Graphics g(img);
        senderEd->paintEntireComponent(g, true);
        receiverEd->paintEntireComponent(g, true);
    }

    REQUIRE(receiver.isTapBusActive());

    receiverEd.reset();
    senderEd.reset();
    receiver.releaseResources();
    sender.releaseResources();
}

// ==============================================================================
// QA-01: Real-Time Audio Torture, Zero Allocation Trap, Bit-Accurate Passthrough & NaN/Inf
// ==============================================================================
TEST_CASE("PluginRT: Bit-accurate passthrough, zero audio-thread allocations, extreme block sizes, and NaN resilience", "[plugin][rt]") {
    ScopedJuceGuiInit gui;

    plugin::DSPAnalysisProcessor proc;
    plugin::DSPAnalysisProcessor companionSender;

    if (auto* sc = proc.getBus(true, 1)) {
        sc->enable(true);
    }
    if (auto* pSendMode = companionSender.apvts().getParameter(plugin::ParamID::routingMode)) {
        pSendMode->setValueNotifyingHost(pSendMode->convertTo0to1(2.0f)); // TapSender
    }

    const double sampleRates[] = {44100.0, 48000.0, 96000.0, 192000.0};
    const int blockSizes[] = {1, 63, 512, 4512, 16384};
    const int routingModes[] = {0, 1, 2};

    gAudioAllocCount = 0;
    std::size_t bitMismatchCount = 0;
    std::size_t totalCheckedSamples = 0;

    juce::MidiBuffer midi;
    std::vector<float> expectedCh0(16384, 0.0f);
    std::vector<float> expectedCh1(16384, 0.0f);

    for (double sr : sampleRates) {
        for (int blockSize : blockSizes) {
            companionSender.prepareToPlay(sr, blockSize);
            proc.prepareToPlay(sr, blockSize);

            juce::AudioBuffer<float> audioBuf(4, blockSize);
            juce::AudioBuffer<float> senderBuf(2, blockSize);

            for (int mode : routingModes) {
                if (auto* pRoute = proc.apvts().getParameter(plugin::ParamID::routingMode)) {
                    pRoute->setValueNotifyingHost(pRoute->convertTo0to1(static_cast<float>(mode)));
                }

                // Deterministic bit-pattern test signal across channels 0 & 1 + distinct sidechain on 2 & 3
                for (int i = 0; i < blockSize; ++i) {
                    const float t = static_cast<float>(i + 1) * 0.0137f + static_cast<float>(mode) * 0.31f;
                    const float s0 = (i == 0) ? -0.0f : std::sin(t) * 0.875f;
                    const float s1 = std::cos(t * 1.618f) * 0.725f - 0.125f;
                    const float sc0 = std::sin(t * 0.73f) * 0.5f;
                    const float sc1 = std::cos(t * 0.73f) * 0.5f;

                    expectedCh0[static_cast<std::size_t>(i)] = s0;
                    expectedCh1[static_cast<std::size_t>(i)] = s1;

                    audioBuf.setSample(0, i, s0);
                    audioBuf.setSample(1, i, s1);
                    audioBuf.setSample(2, i, sc0);
                    audioBuf.setSample(3, i, sc1);

                    senderBuf.setSample(0, i, sc0);
                    senderBuf.setSample(1, i, sc1);
                }

                if (mode == 1) {
                    ScopedAudioAllocTrap trapSender;
                    companionSender.processBlock(senderBuf, midi);
                }

                {
                    ScopedAudioAllocTrap trapProc;
                    proc.processBlock(audioBuf, midi);
                }

                const float* out0 = audioBuf.getReadPointer(0);
                const float* out1 = audioBuf.getReadPointer(1);
                for (int i = 0; i < blockSize; ++i) {
                    const float exp0 = expectedCh0[static_cast<std::size_t>(i)];
                    const float exp1 = expectedCh1[static_cast<std::size_t>(i)];
                    if (out0[i] != exp0 || std::bit_cast<std::uint32_t>(out0[i]) != std::bit_cast<std::uint32_t>(exp0)) {
                        ++bitMismatchCount;
                    }
                    if (out1[i] != exp1 || std::bit_cast<std::uint32_t>(out1[i]) != std::bit_cast<std::uint32_t>(exp1)) {
                        ++bitMismatchCount;
                    }
                    totalCheckedSamples += 2;
                }
            }
        }
    }

    // Also test host contract violation: prepareToPlay(48000, 512) followed by oversized 16384-sample block
    proc.prepareToPlay(48000.0, 512);
    {
        juce::AudioBuffer<float> oversizedBuf(4, 16384);
        for (int i = 0; i < 16384; ++i) {
            const float v0 = 0.25f * std::sin(static_cast<float>(i) * 0.05f);
            const float v1 = -0.25f * std::cos(static_cast<float>(i) * 0.05f);
            expectedCh0[static_cast<std::size_t>(i)] = v0;
            expectedCh1[static_cast<std::size_t>(i)] = v1;
            oversizedBuf.setSample(0, i, v0);
            oversizedBuf.setSample(1, i, v1);
            oversizedBuf.setSample(2, i, v0);
            oversizedBuf.setSample(3, i, v1);
        }
        {
            ScopedAudioAllocTrap trapOversized;
            proc.processBlock(oversizedBuf, midi);
        }
        for (int i = 0; i < 16384; ++i) {
            if (std::bit_cast<std::uint32_t>(oversizedBuf.getSample(0, i)) != std::bit_cast<std::uint32_t>(expectedCh0[static_cast<std::size_t>(i)]) ||
                std::bit_cast<std::uint32_t>(oversizedBuf.getSample(1, i)) != std::bit_cast<std::uint32_t>(expectedCh1[static_cast<std::size_t>(i)])) {
                ++bitMismatchCount;
            }
        }
    }

    REQUIRE(totalCheckedSamples > 0);
    REQUIRE(bitMismatchCount == 0);
    REQUIRE(gAudioAllocCount == 0);

    // NaN, +Inf, -Inf, and Subnormal (1e-40f) Resilience Torture + Worker & GUI Render
    if (auto* pRoute = proc.apvts().getParameter(plugin::ParamID::routingMode)) {
        pRoute->setValueNotifyingHost(pRoute->convertTo0to1(0.0f)); // SidechainInput
    }
    proc.prepareToPlay(48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    REQUIRE(editor != nullptr);
    auto* typedEd = dynamic_cast<ui::PluginEditor*>(editor.get());
    REQUIRE(typedEd != nullptr);

    juce::AudioBuffer<float> nanBuf(4, 512);
    for (int block = 0; block < 12; ++block) {
        for (int ch = 0; ch < 4; ++ch) {
            float* dst = nanBuf.getWritePointer(ch);
            for (int i = 0; i < 512; ++i) {
                if (i == 0) dst[i] = std::numeric_limits<float>::quiet_NaN();
                else if (i == 1) dst[i] = std::numeric_limits<float>::infinity();
                else if (i == 2) dst[i] = -std::numeric_limits<float>::infinity();
                else if (i == 3) dst[i] = 1.0e-40f;  // Positive subnormal
                else if (i == 4) dst[i] = -1.0e-40f; // Negative subnormal
                else dst[i] = 0.4f * std::sin(2.0f * 3.14159265f * 1000.0f * static_cast<float>(i) / 48000.0f);
            }
        }

        {
            ScopedAudioAllocTrap trapNan;
            proc.processBlock(nanBuf, midi);
        }
    }
    REQUIRE(gAudioAllocCount == 0);

    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    typedEd->tickForTesting();

    juce::Image nanCanvas(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
    for (int v = 0; v < 4; ++v) {
        if (v == 0) typedEd->setViewForTesting(0, 0);
        else if (v == 1) typedEd->setViewForTesting(1, 0);
        else if (v == 2) typedEd->setViewForTesting(1, 1);
        else typedEd->setViewForTesting(2, 0);

        juce::Graphics g(nanCanvas);
        editor->paintEntireComponent(g, true);
    }

    // Verify automatic finite recovery after NaN/Inf storm WITHOUT manual Reset
    for (int block = 0; block < 24; ++block) {
        for (int ch = 0; ch < 4; ++ch) {
            float* dst = nanBuf.getWritePointer(ch);
            for (int i = 0; i < 512; ++i) {
                const int idx = block * 512 + i;
                dst[i] = 0.5f * std::sin(2.0f * 3.14159265f * 1000.0f * static_cast<float>(idx) / 48000.0f);
            }
        }
        ScopedAudioAllocTrap trapRecovery;
        proc.processBlock(nanBuf, midi);
    }
    REQUIRE(gAudioAllocCount == 0);

    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    dsp::TransferFunctionFrame recoveredFrame;
    REQUIRE(proc.worker().fetchLatestFrame(recoveredFrame));
    REQUIRE(recoveredFrame.numBins > 2);
    for (std::size_t k = 0; k < recoveredFrame.numBins; ++k) {
        REQUIRE(std::isfinite(recoveredFrame.magnitudeDb[k]));
        REQUIRE(std::isfinite(recoveredFrame.phaseWrappedDeg[k]));
        REQUIRE(std::isfinite(recoveredFrame.coherence[k]));
    }
    REQUIRE(recoveredFrame.dynamicsFrame.hasCrest);
    REQUIRE(std::isfinite(recoveredFrame.dynamicsFrame.crestInDb));
    REQUIRE(std::isfinite(recoveredFrame.dynamicsFrame.crestOutDb));
    REQUIRE(recoveredFrame.harmonicFrame.hasData);
    REQUIRE(std::isfinite(recoveredFrame.harmonicFrame.thdPlusNoisePercent));
    REQUIRE(recoveredFrame.harmonicFrame.thdPlusNoisePercent < 0.2f);

    editor.reset();
    proc.releaseResources();
    companionSender.releaseResources();
}

// ==============================================================================
// QA-01: Offscreen UI PNG Snapshot Export Across All Views, Submodes & Window Sizes
// ==============================================================================
TEST_CASE("PluginUI: Export offscreen PNG snapshots across all views, submodes, and window sizes", "[plugin][ui][snapshots]") {
    ScopedJuceGuiInit gui;

    // Resolve build-vst3/ui_snapshots deterministically
    juce::File cwd = juce::File::getCurrentWorkingDirectory();
    juce::File buildDir = cwd.getChildFile("build-vst3");
    if (!buildDir.isDirectory()) {
        const juce::File exeFile = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
        buildDir = exeFile.getParentDirectory().getParentDirectory();
    }
    juce::File snapshotDir = buildDir.getChildFile("ui_snapshots");
    REQUIRE(snapshotDir.createDirectory().wasOk());

    plugin::DSPAnalysisProcessor proc;
    if (auto* sc = proc.getBus(true, 1)) {
        sc->enable(true);
    }

    auto setParamReal = [&](const char* paramId, float realValue) {
        if (auto* p = proc.apvts().getParameter(paramId)) {
            p->setValueNotifyingHost(p->convertTo0to1(realValue));
        }
    };

    setParamReal(plugin::ParamID::routingMode, 0.0f);     // DAW Sidechain -> SIDECHAIN: OK
    setParamReal(plugin::ParamID::fftSizeIndex, 2.0f);    // 4096 FFT
    setParamReal(plugin::ParamID::averagingAlpha, 0.35f); // Responsive convergence for deterministic test
    setParamReal(plugin::ParamID::showH2, 1.0f);          // Show H2 trace too for comprehensive visual audit
    setParamReal(plugin::ParamID::coherenceThreshold, 0.40f);

    constexpr double fs = 48000.0;
    constexpr int blockSize = 1024;
    proc.prepareToPlay(fs, blockSize);

    std::unique_ptr<juce::AudioProcessorEditor> editor(proc.createEditor());
    REQUIRE(editor != nullptr);
    auto* typedEd = dynamic_cast<ui::PluginEditor*>(editor.get());
    REQUIRE(typedEd != nullptr);

    juce::MidiBuffer midi;
    juce::AudioBuffer<float> block(4, blockSize);

    // Simple 2-stage biquad + integer delay state on MEAS channel to create a realistic DUT transfer curve
    constexpr int delaySamples = 12; // 0.25 ms @ 48 kHz
    std::vector<double> delayLine(64, 0.0);
    std::size_t delayWrite = 0;

    auto makePeaking = [&](double f0, double q, double gainDb) {
        struct Biquad {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double z1 = 0, z2 = 0;
            double process(double x) noexcept {
                const double y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
        } bq;
        const double A = std::pow(10.0, gainDb / 40.0);
        const double w0 = 2.0 * 3.14159265358979323846 * f0 / fs;
        const double alpha = std::sin(w0) / (2.0 * q);
        const double cosw0 = std::cos(w0);
        const double a0 = 1.0 + alpha / A;
        bq.b0 = (1.0 + alpha * A) / a0;
        bq.b1 = (-2.0 * cosw0) / a0;
        bq.b2 = (1.0 - alpha * A) / a0;
        bq.a1 = (-2.0 * cosw0) / a0;
        bq.a2 = (1.0 - alpha / A) / a0;
        return bq;
    };
    auto bqBoost = makePeaking(220.0, 1.1, 6.0);
    auto bqDip   = makePeaking(1600.0, 1.8, -8.5);
    auto bqAir   = makePeaking(8500.0, 0.9, 4.5);
    auto bqNoise = makePeaking(3400.0, 4.0, 18.0); // Narrow uncorrelated noise band to exercise Coherence < 40% blanking

    std::uint32_t rngRef = 0x13579BDFu;
    std::uint32_t rngNoise = 0x2468ACE0u;
    auto nextUniform = [](std::uint32_t& state) noexcept -> double {
        state = state * 1664525u + 1013904223u;
        return (static_cast<double>(state & 0x00FFFFFFu) / 8388608.0) - 1.0;
    };

    auto pumpWorkerAndUi = [&](int msTotal) {
        const int steps = std::max(1, msTotal / 10);
        for (int i = 0; i < steps; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            typedEd->tickForTesting();
        }
    };

    auto savePngSnapshot = [&](const char* filename) {
        const juce::File outFile = snapshotDir.getChildFile(filename);
        if (outFile.existsAsFile()) {
            outFile.deleteFile();
        }

        juce::Image snapshotImg(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
        {
            juce::Graphics g(snapshotImg);
            editor->paintEntireComponent(g, true);
        }

        juce::FileOutputStream stream(outFile);
        REQUIRE(stream.openedOk());
        juce::PNGImageFormat pngFormat;
        REQUIRE(pngFormat.writeImageToStream(snapshotImg, stream));
        stream.flush();

        REQUIRE(outFile.existsAsFile());
        REQUIRE(outFile.getSize() > 5000);
    };

    // --------------------------------------------------------------------------
    // Stage 1: Continuous Broadband Excitation + 3-Band EQ + 12-spl Delay + 3.4 kHz Noise Notch
    // --------------------------------------------------------------------------
    setParamReal(plugin::ParamID::averagingAlpha, 0.12f); // Smooth spectral averaging across 64 blocks
    for (int b = 0; b < 64; ++b) {
        for (int i = 0; i < blockSize; ++i) {
            const double refS = nextUniform(rngRef) * 0.25;

            delayLine[delayWrite] = refS;
            const double delayed = delayLine[(delayWrite + delayLine.size() - delaySamples) % delayLine.size()];
            delayWrite = (delayWrite + 1) % delayLine.size();

            const double eqOut = bqAir.process(bqDip.process(bqBoost.process(delayed)));
            const double narrowNoise = (bqNoise.process(nextUniform(rngNoise)) - nextUniform(rngNoise)) * 0.09;
            const double measS = eqOut + narrowNoise;

            block.setSample(0, i, static_cast<float>(measS));
            block.setSample(1, i, static_cast<float>(measS));
            block.setSample(2, i, static_cast<float>(refS));
            block.setSample(3, i, static_cast<float>(refS));
        }
        proc.processBlock(block, midi);
    }
    pumpWorkerAndUi(150);

    editor->setSize(1280, 800);
    typedEd->setAdvancedOpenForTesting(false);

    // 1. 01_linear_split_1280x800.png
    setParamReal(plugin::ParamID::coherenceMode, 0.0f);
    setParamReal(plugin::ParamID::coherenceThreshold, 0.40f);
    typedEd->setViewForTesting(0, 0);
    typedEd->tickForTesting();
    savePngSnapshot("01_linear_split_1280x800.png");

    // 2. 02_linear_inline_1280x800.png
    setParamReal(plugin::ParamID::coherenceMode, 1.0f);
    setParamReal(plugin::ParamID::coherenceThreshold, 0.40f);
    typedEd->setViewForTesting(0, 0);
    typedEd->tickForTesting();
    savePngSnapshot("02_linear_inline_1280x800.png");

    // 3. 03_linear_overlay_1280x800.png
    setParamReal(plugin::ParamID::coherenceMode, 2.0f);
    setParamReal(plugin::ParamID::coherenceThreshold, 0.40f);
    typedEd->setViewForTesting(0, 0);
    typedEd->tickForTesting();
    savePngSnapshot("03_linear_overlay_1280x800.png");

    // 7. 07_advanced_drawer_1280x800.png
    setParamReal(plugin::ParamID::coherenceMode, 0.0f);
    typedEd->setViewForTesting(0, 0);
    typedEd->setAdvancedOpenForTesting(true);
    typedEd->tickForTesting();
    savePngSnapshot("07_advanced_drawer_1280x800.png");

    // 8. 08_min_size_1240x620.png
    editor->setSize(1240, 620);
    typedEd->setViewForTesting(0, 0);
    typedEd->setAdvancedOpenForTesting(true);
    typedEd->tickForTesting();
    savePngSnapshot("08_min_size_1240x620.png");

    // --------------------------------------------------------------------------
    // Stage 2: Clean 1 kHz Compressor Ramp (-58 .. -1 dBFS, 4:1 above -18 dBFS, +4 dB Makeup)
    // --------------------------------------------------------------------------
    editor->setSize(1280, 800);
    typedEd->setAdvancedOpenForTesting(false);
    proc.worker().requestResetAveraging();
    pumpWorkerAndUi(40);

    {
        const int rampBlocks = 48;
        const int totalRampSamples = rampBlocks * blockSize;
        const double makeupLin = std::pow(10.0, 4.0 / 20.0);
        const double threshLin = std::pow(10.0, -18.0 / 20.0);

        for (int b = 0; b < rampBlocks; ++b) {
            for (int i = 0; i < blockSize; ++i) {
                const int idx = b * blockSize + i;
                const double frac = static_cast<double>(idx) / static_cast<double>(totalRampSamples);
                const double inDb = -58.0 + frac * 57.0;
                const double amp = std::pow(10.0, inDb / 20.0);
                const double carrier = std::sin(2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(idx) / fs);
                const double refSample = carrier * amp;

                double outAmp = amp;
                if (amp > threshLin) {
                    const double overDb = 20.0 * std::log10(amp / threshLin);
                    outAmp = threshLin * std::pow(10.0, (overDb / 4.0) / 20.0);
                }
                const double measSample = carrier * outAmp * makeupLin;

                block.setSample(0, i, static_cast<float>(measSample));
                block.setSample(1, i, static_cast<float>(measSample));
                block.setSample(2, i, static_cast<float>(refSample));
                block.setSample(3, i, static_cast<float>(refSample));
            }
            proc.processBlock(block, midi);
        }
    }
    pumpWorkerAndUi(120);

    // 4. 04_dynamics_ramp_1280x800.png
    typedEd->setViewForTesting(1, 0);
    typedEd->tickForTesting();
    savePngSnapshot("04_dynamics_ramp_1280x800.png");

    // --------------------------------------------------------------------------
    // Stage 3: Step Transient (-30 -> -4 -> -30 dBFS, tau_atk=18ms, tau_rel=75ms)
    // --------------------------------------------------------------------------
    proc.worker().requestResetAveraging();
    proc.worker().requestRetriggerDynamics();
    pumpWorkerAndUi(40);

    {
        const int stepBlocks = 36;
        const double ampQuiet = std::pow(10.0, -30.0 / 20.0);
        const double ampLoud  = std::pow(10.0, -4.0 / 20.0);
        const double alphaAtk = 1.0 - std::exp(-1.0 / (fs * 0.018));
        const double alphaRel = 1.0 - std::exp(-1.0 / (fs * 0.075));
        double currentGrDb = 0.0;

        for (int b = 0; b < stepBlocks; ++b) {
            for (int i = 0; i < blockSize; ++i) {
                const int idx = b * blockSize + i;
                const double tMs = (static_cast<double>(idx) / fs) * 1000.0;
                const bool isLoud = (tMs >= 100.0 && tMs < 340.0);
                const double inAmp = isLoud ? ampLoud : ampQuiet;
                const double targetGrDb = isLoud ? -9.5 : 0.0;

                if (targetGrDb < currentGrDb) {
                    currentGrDb += alphaAtk * (targetGrDb - currentGrDb);
                } else {
                    currentGrDb += alphaRel * (targetGrDb - currentGrDb);
                }

                const double gainLin = std::pow(10.0, currentGrDb / 20.0);
                const double carrier = std::sin(2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(idx) / fs);
                const float refS = static_cast<float>(carrier * inAmp);
                const float measS = static_cast<float>(carrier * inAmp * gainLin);

                block.setSample(0, i, measS);
                block.setSample(1, i, measS);
                block.setSample(2, i, refS);
                block.setSample(3, i, refS);
            }
            proc.processBlock(block, midi);
        }
    }
    pumpWorkerAndUi(120);

    // 5. 05_dynamics_atk_rel_1280x800.png
    typedEd->setViewForTesting(1, 1);
    typedEd->tickForTesting();
    savePngSnapshot("05_dynamics_atk_rel_1280x800.png");

    // --------------------------------------------------------------------------
    // Stage 4: 1 kHz Sine Carrier + Controlled H2..H5 Harmonic Saturation
    // --------------------------------------------------------------------------
    for (int b = 0; b < 16; ++b) {
        for (int i = 0; i < blockSize; ++i) {
            const int idx = b * blockSize + i;
            const double ph = 2.0 * 3.14159265358979323846 * 1000.0 * static_cast<double>(idx) / fs;
            const double refS = 0.5 * std::sin(ph); // -6 dBFS fundamental
            const double measS = refS
                               + 0.0316 * std::sin(2.0 * ph)  // H2 @ -24 dBc
                               + 0.0125 * std::sin(3.0 * ph)  // H3 @ -32 dBc
                               + 0.0040 * std::sin(4.0 * ph)  // H4 @ -42 dBc
                               + 0.0016 * std::sin(5.0 * ph); // H5 @ -50 dBc
            block.setSample(0, i, static_cast<float>(measS));
            block.setSample(1, i, static_cast<float>(measS));
            block.setSample(2, i, static_cast<float>(refS));
            block.setSample(3, i, static_cast<float>(refS));
        }
        proc.processBlock(block, midi);
    }
    pumpWorkerAndUi(100);

    // 6. 06_harmonics_1280x800.png
    typedEd->setViewForTesting(2, 0);
    typedEd->tickForTesting();
    savePngSnapshot("06_harmonics_1280x800.png");

    // Also exercise HelpOverlay offscreen render to verify UTF-8 text rendering safety
    typedEd->setHelpOpenForTesting(true);
    {
        juce::Image helpImg(juce::Image::ARGB, editor->getWidth(), editor->getHeight(), true);
        juce::Graphics g(helpImg);
        editor->paintEntireComponent(g, true);
    }
    typedEd->setHelpOpenForTesting(false);

    editor.reset();
    proc.releaseResources();
}
