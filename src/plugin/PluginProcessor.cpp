#include "PluginProcessor.h"
#include "ui/PluginEditor.h"

#include <algorithm>
#include <cmath>

namespace plugin {

namespace {
void extractChannelMono(const juce::AudioBuffer<float>& busBuffer,
                        dsp::ChannelMode mode,
                        int startSample,
                        int numSamples,
                        double* dest,
                        float& ioPeak) noexcept {
    const int numCh = busBuffer.getNumChannels();
    if (numCh <= 0) {
        std::fill_n(dest, numSamples, 0.0);
        return;
    }

    const float* chL = busBuffer.getReadPointer(0) + startSample;
    const float* chR = ((numCh > 1) ? busBuffer.getReadPointer(1) : busBuffer.getReadPointer(0)) + startSample;

    float peak = ioPeak;
    if (mode == dsp::ChannelMode::Left) {
        for (int i = 0; i < numSamples; ++i) {
            const float s = chL[i];
            const double v = std::isfinite(s) ? static_cast<double>(s) : 0.0;
            dest[i] = v;
            peak = std::max(peak, static_cast<float>(std::abs(v)));
        }
    } else if (mode == dsp::ChannelMode::Right) {
        for (int i = 0; i < numSamples; ++i) {
            const float s = chR[i];
            const double v = std::isfinite(s) ? static_cast<double>(s) : 0.0;
            dest[i] = v;
            peak = std::max(peak, static_cast<float>(std::abs(v)));
        }
    } else {
        for (int i = 0; i < numSamples; ++i) {
            const float s = 0.5f * (chL[i] + chR[i]);
            const double v = std::isfinite(s) ? static_cast<double>(s) : 0.0;
            dest[i] = v;
            peak = std::max(peak, static_cast<float>(std::abs(v)));
        }
    }
    ioPeak = peak;
}
} // namespace

DSPAnalysisProcessor::DSPAnalysisProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Main Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Main Output", juce::AudioChannelSet::stereo(), true)
                         .withInput("Sidechain (Reference)", juce::AudioChannelSet::stereo(), false)),
      apvts_(*this, nullptr, "PARAMETERS", createParameterLayout()) {
    routingModeParam_      = apvts_.getRawParameterValue(ParamID::routingMode);
    tapChannelParam_       = apvts_.getRawParameterValue(ParamID::tapChannel);
    swapRefMeasParam_      = apvts_.getRawParameterValue(ParamID::swapRefMeas);
    channelModeParam_      = apvts_.getRawParameterValue(ParamID::channelMode);
    fftSizeIndexParam_     = apvts_.getRawParameterValue(ParamID::fftSizeIndex);
    windowTypeParam_       = apvts_.getRawParameterValue(ParamID::windowType);
    averagingModeParam_    = apvts_.getRawParameterValue(ParamID::averagingMode);
    averagingAlphaParam_   = apvts_.getRawParameterValue(ParamID::averagingAlpha);
    linearAvgCountParam_   = apvts_.getRawParameterValue(ParamID::linearAvgCount);
    smoothingModeParam_    = apvts_.getRawParameterValue(ParamID::smoothingMode);
    delayCompEnabledParam_ = apvts_.getRawParameterValue(ParamID::delayCompEnabled);
    delayCompMsParam_      = apvts_.getRawParameterValue(ParamID::delayCompMs);

    scratchMain_.assign(32768, 0.0);
    scratchSidechain_.assign(32768, 0.0);
    tapFloatScratch_.assign(32768, 0.0f);

    apvts_.addParameterListener(ParamID::fftSizeIndex, this);
    apvts_.addParameterListener(ParamID::windowType, this);
    apvts_.addParameterListener(ParamID::averagingMode, this);
    apvts_.addParameterListener(ParamID::averagingAlpha, this);
    apvts_.addParameterListener(ParamID::linearAvgCount, this);
    apvts_.addParameterListener(ParamID::smoothingMode, this);
    apvts_.addParameterListener(ParamID::delayCompEnabled, this);
    apvts_.addParameterListener(ParamID::delayCompMs, this);
    apvts_.addParameterListener(ParamID::routingMode, this);
    apvts_.addParameterListener(ParamID::tapChannel, this);
}

DSPAnalysisProcessor::~DSPAnalysisProcessor() {
    apvts_.removeParameterListener(ParamID::fftSizeIndex, this);
    apvts_.removeParameterListener(ParamID::windowType, this);
    apvts_.removeParameterListener(ParamID::averagingMode, this);
    apvts_.removeParameterListener(ParamID::averagingAlpha, this);
    apvts_.removeParameterListener(ParamID::linearAvgCount, this);
    apvts_.removeParameterListener(ParamID::smoothingMode, this);
    apvts_.removeParameterListener(ParamID::delayCompEnabled, this);
    apvts_.removeParameterListener(ParamID::delayCompMs, this);
    apvts_.removeParameterListener(ParamID::routingMode, this);
    apvts_.removeParameterListener(ParamID::tapChannel, this);

    if (registeredTapChannel_ >= 0) {
        dsp::InterPluginBus::getInstance().unregisterSender(registeredTapChannel_);
        registeredTapChannel_ = -1;
    }
}

bool DSPAnalysisProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto mainIn = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut) {
        return false;
    }
    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo()) {
        return false;
    }

    if (layouts.inputBuses.size() > 1) {
        const auto scIn = layouts.inputBuses[1];
        if (!scIn.isDisabled() &&
            scIn != juce::AudioChannelSet::mono() &&
            scIn != juce::AudioChannelSet::stereo()) {
            return false;
        }
    }

    return true;
}

void DSPAnalysisProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    const double safeSampleRate = (std::isfinite(sampleRate) && sampleRate > 1000.0) ? sampleRate : 48000.0;
    const int safeBlockSize = std::max(1, samplesPerBlock);

    currentSampleRate_.store(safeSampleRate, std::memory_order_relaxed);
    currentBlockSize_.store(safeBlockSize, std::memory_order_relaxed);

    const std::size_t maxBlock = std::max<std::size_t>(32768, static_cast<std::size_t>(safeBlockSize) * 2);
    scratchMain_.assign(maxBlock, 0.0);
    scratchSidechain_.assign(maxBlock, 0.0);
    tapFloatScratch_.assign(maxBlock, 0.0f);

    if (registeredTapChannel_ >= 0) {
        dsp::InterPluginBus::getInstance().registerSender(registeredTapChannel_, "TapSender", safeSampleRate);
    }

    worker_.prepare(safeSampleRate, maxBlock);
    syncWorkerConfig();
}

void DSPAnalysisProcessor::releaseResources() {
    if (registeredTapChannel_ >= 0) {
        dsp::InterPluginBus::getInstance().unregisterSender(registeredTapChannel_);
        registeredTapChannel_ = -1;
    }
}

void DSPAnalysisProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages) {
    juce::ScopedNoDenormals noDenormals;
    juce::ignoreUnused(midiMessages);

    const int numSamples = buffer.getNumSamples();
    if (numSamples <= 0) {
        return;
    }

    auto mainBus = getBusBuffer(buffer, true, 0);
    const auto chMode = static_cast<dsp::ChannelMode>(
        static_cast<int>(channelModeParam_->load(std::memory_order_relaxed)));
    const bool swap = swapRefMeasParam_->load(std::memory_order_relaxed) >= 0.5f;

    const auto routing = static_cast<dsp::RoutingMode>(
        static_cast<int>(routingModeParam_->load(std::memory_order_relaxed)));
    currentRoutingMode_.store(static_cast<int>(routing), std::memory_order_relaxed);

    const int tapCh = std::max(0, static_cast<int>(tapChannelParam_->load(std::memory_order_relaxed)));
    const int chunkCap = static_cast<int>(scratchMain_.size());
    if (chunkCap <= 0) {
        return;
    }

    // MODE 1: Tap Sender (Pre-FX tap in Ableton or any DAW)
    if (routing == dsp::RoutingMode::TapSender) {
        if (registeredTapChannel_ != tapCh) {
            if (registeredTapChannel_ >= 0) {
                dsp::InterPluginBus::getInstance().unregisterSender(registeredTapChannel_);
            }
            registeredTapChannel_ = tapCh;
            dsp::InterPluginBus::getInstance().registerSender(
                tapCh, "TapSender", currentSampleRate_.load(std::memory_order_relaxed));
        }

        float mainPeak = 0.0f;
        for (int offset = 0; offset < numSamples; offset += chunkCap) {
            const int chunkSamples = std::min(numSamples - offset, chunkCap);
            extractChannelMono(mainBus, chMode, offset, chunkSamples, scratchMain_.data(), mainPeak);

            for (int i = 0; i < chunkSamples; ++i) {
                const float s = static_cast<float>(scratchMain_[i]);
                tapFloatScratch_[i] = std::isfinite(s) ? s : 0.0f;
            }
            dsp::InterPluginBus::getInstance().pushSamples(
                tapCh, tapFloatScratch_.data(), static_cast<std::size_t>(chunkSamples));
        }

        refPeak_.store(mainPeak, std::memory_order_relaxed);
        measPeak_.store(0.0f, std::memory_order_relaxed);
        tapBusActive_.store(true, std::memory_order_relaxed);
        sidechainActive_.store(false, std::memory_order_relaxed);
        return; // Sender only passes audio through bit-accurately and broadcasts to receiver
    }

    // In analysis modes, unregister if we previously were sender
    if (registeredTapChannel_ >= 0) {
        dsp::InterPluginBus::getInstance().unregisterSender(registeredTapChannel_);
        registeredTapChannel_ = -1;
    }

    float mainPeak = 0.0f;
    float refPeak = 0.0f;

    // MODE 2: Plugin Tap Bus (Receiver mode - connects to Tap Sender before FX)
    if (routing == dsp::RoutingMode::PluginTapBus) {
        const bool senderActive = dsp::InterPluginBus::getInstance().isSenderActive(tapCh);
        tapBusActive_.store(senderActive, std::memory_order_relaxed);
        sidechainActive_.store(false, std::memory_order_relaxed);

        for (int offset = 0; offset < numSamples; offset += chunkCap) {
            const int chunkSamples = std::min(numSamples - offset, chunkCap);
            extractChannelMono(mainBus, chMode, offset, chunkSamples, scratchMain_.data(), mainPeak);

            if (senderActive) {
                const std::size_t read = dsp::InterPluginBus::getInstance().pullSamples(
                    tapCh, tapFloatScratch_.data(), static_cast<std::size_t>(chunkSamples));

                for (std::size_t i = 0; i < read; ++i) {
                    const float s = tapFloatScratch_[i];
                    const double v = std::isfinite(s) ? static_cast<double>(s) : 0.0;
                    scratchSidechain_[i] = v;
                    refPeak = std::max(refPeak, static_cast<float>(std::abs(v)));
                }
                if (read < static_cast<std::size_t>(chunkSamples)) {
                    std::fill_n(scratchSidechain_.data() + read,
                                static_cast<std::size_t>(chunkSamples) - read,
                                0.0);
                }
            } else {
                std::fill_n(scratchSidechain_.data(), chunkSamples, 0.0);
            }

            if (!swap) {
                worker_.pushAudioBlock(scratchSidechain_.data(), scratchMain_.data(), static_cast<std::size_t>(chunkSamples));
            } else {
                worker_.pushAudioBlock(scratchMain_.data(), scratchSidechain_.data(), static_cast<std::size_t>(chunkSamples));
            }
        }
    }
    // MODE 0: Standard DAW Sidechain Bus (Reaper, Cubase, Studio One)
    else {
        tapBusActive_.store(false, std::memory_order_relaxed);
        const bool scBusEnabled = (getBusCount(true) > 1) && getBus(true, 1)->isEnabled();
        const int scChannels = scBusEnabled ? getBusBuffer(buffer, true, 1).getNumChannels() : 0;
        const bool hasSidechain = scBusEnabled && (scChannels > 0);
        sidechainActive_.store(hasSidechain, std::memory_order_relaxed);

        for (int offset = 0; offset < numSamples; offset += chunkCap) {
            const int chunkSamples = std::min(numSamples - offset, chunkCap);
            extractChannelMono(mainBus, chMode, offset, chunkSamples, scratchMain_.data(), mainPeak);

            if (hasSidechain) {
                auto scBus = getBusBuffer(buffer, true, 1);
                extractChannelMono(scBus, chMode, offset, chunkSamples, scratchSidechain_.data(), refPeak);
            } else {
                std::fill_n(scratchSidechain_.data(), chunkSamples, 0.0);
            }

            if (!swap) {
                worker_.pushAudioBlock(scratchSidechain_.data(), scratchMain_.data(), static_cast<std::size_t>(chunkSamples));
            } else {
                worker_.pushAudioBlock(scratchMain_.data(), scratchSidechain_.data(), static_cast<std::size_t>(chunkSamples));
            }
        }
    }

    if (!swap) {
        refPeak_.store(refPeak, std::memory_order_relaxed);
        measPeak_.store(mainPeak, std::memory_order_relaxed);
    } else {
        refPeak_.store(mainPeak, std::memory_order_relaxed);
        measPeak_.store(refPeak, std::memory_order_relaxed);
    }
}

void DSPAnalysisProcessor::parameterChanged(const juce::String&, float) {
    syncWorkerConfig();
}

void DSPAnalysisProcessor::syncWorkerConfig() noexcept {
    dsp::TransferFunctionConfig cfg;
    cfg.sampleRate = currentSampleRate_.load(std::memory_order_relaxed);
    cfg.fftSize = fftSizeFromIndex(
        static_cast<int>(fftSizeIndexParam_->load(std::memory_order_relaxed)));
    cfg.windowType = static_cast<dsp::WindowType>(
        static_cast<int>(windowTypeParam_->load(std::memory_order_relaxed)));
    cfg.averagingMode = static_cast<dsp::AveragingMode>(
        static_cast<int>(averagingModeParam_->load(std::memory_order_relaxed)));
    cfg.exponentialAlpha = static_cast<double>(
        averagingAlphaParam_->load(std::memory_order_relaxed));
    cfg.linearAverageCount = static_cast<std::size_t>(
        linearAvgCountParam_->load(std::memory_order_relaxed));
    cfg.hopFraction = 0.25;
    cfg.smoothingMode = static_cast<dsp::SmoothingMode>(
        static_cast<int>(smoothingModeParam_->load(std::memory_order_relaxed)));

    const bool delayCompOn =
        delayCompEnabledParam_->load(std::memory_order_relaxed) >= 0.5f;
    const double delayMs = static_cast<double>(
        delayCompMsParam_->load(std::memory_order_relaxed));
    cfg.delayCompensationSamples = delayCompOn ? (delayMs * cfg.sampleRate / 1000.0) : 0.0;

    worker_.requestConfigUpdate(cfg);
}

void DSPAnalysisProcessor::getStateInformation(juce::MemoryBlock& destData) {
    auto state = apvts_.copyState();
    std::unique_ptr<juce::XmlElement> xml(state.createXml());
    if (xml != nullptr) {
        copyXmlToBinary(*xml, destData);
    }
}

void DSPAnalysisProcessor::setStateInformation(const void* data, int sizeInBytes) {
    if (data == nullptr || sizeInBytes <= 0) {
        return;
    }
    std::unique_ptr<juce::XmlElement> xmlState(getXmlFromBinary(data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName(apvts_.state.getType())) {
        auto tree = juce::ValueTree::fromXml(*xmlState);
        if (tree.isValid()) {
            apvts_.replaceState(tree);
            syncWorkerConfig();
        }
    }
}

juce::AudioProcessorEditor* DSPAnalysisProcessor::createEditor() {
    return new ui::PluginEditor(*this);
}

} // namespace plugin

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() {
    return new plugin::DSPAnalysisProcessor();
}
