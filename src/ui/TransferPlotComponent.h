#pragma once

#include "dsp/AnalysisTypes.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace ui {

/**
 * High-Precision Multi-Panel Transfer Function Graph:
 *   1. Magnitude (dB) [H1 with Smaart-style Coherence Color/Blanking + optional H2 + A/B Snapshots]
 *   2. Phase (degrees, wrapped or unwrapped, with Coherence Color/Blanking + A/B Snapshots)
 *   3. Coherence (Split 3rd panel, In-Line 2-panel maximized mode, or Overlaid trace on Magnitude)
 * Features Apple dark styling, interactive delta cursor, and zero heap allocations in paint().
 */
class TransferPlotComponent final : public juce::Component {
public:
    enum class CoherenceViewMode : int {
        Split = 0,   // Classic 3 panels (Magnitude + Phase + Coherence) + Smaart trace weighting
        InLine = 1,  // 2 large panels (Magnitude + Phase); coherence shown via trace color/fade/dots
        Overlay = 2  // 2 large panels + thin Coherence trace overlaid on Magnitude panel
    };

    TransferPlotComponent();

    void updateFrame(const dsp::TransferFunctionFrame& frame);
    void setDisplayOptions(bool unwrapPhase,
                           bool showH2,
                           float magRangeDb,
                           int coherenceMode = 0,
                           float coherenceThreshold = 0.40f);

    void setSnapshotA(const dsp::TransferFunctionFrame& frame);
    void setSnapshotB(const dsp::TransferFunctionFrame& frame);
    void setShowSnapshotA(bool show);
    void setShowSnapshotB(bool show);

    void paint(juce::Graphics& g) override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;

    static constexpr double kMinFreqHz = 20.0;
    static constexpr double kMaxFreqHz = 20000.0;
    static constexpr float kLeftMargin = 58.0f;
    static constexpr float kRightMargin = 26.0f;

private:
    float freqToX(double freqHz, float left, float width) const noexcept;
    double xToFreq(float x, float left, float width) const noexcept;
    std::size_t freqToBin(const dsp::TransferFunctionFrame& f, double freqHz) const noexcept;

    void drawFrequencyGrid(juce::Graphics& g, juce::Rectangle<float> area, bool drawLabels) const;
    void drawCoherenceWeightedTrace(juce::Graphics& g,
                                    juce::Rectangle<float> area,
                                    const dsp::TransferFunctionFrame& f,
                                    const std::vector<double>& values,
                                    float minVal,
                                    float maxVal,
                                    juce::Colour baseColor,
                                    float baseWidth,
                                    bool breakOnPhaseWrap) const;
    void drawMagnitudePanel(juce::Graphics& g, juce::Rectangle<float> area, bool overlayCoherence) const;
    void drawPhasePanel(juce::Graphics& g, juce::Rectangle<float> area, bool drawFreqAxisLabels) const;
    void drawCoherencePanel(juce::Graphics& g, juce::Rectangle<float> area) const;
    void drawCursorReadout(juce::Graphics& g, juce::Rectangle<float> fullPlotArea) const;

    dsp::TransferFunctionFrame frame_;
    dsp::TransferFunctionFrame snapshotA_;
    dsp::TransferFunctionFrame snapshotB_;
    bool hasData_ = false;
    bool hasSnapshotA_ = false;
    bool hasSnapshotB_ = false;
    bool showSnapshotA_ = true;
    bool showSnapshotB_ = true;

    bool unwrapPhase_ = false;
    bool showH2_ = false;
    float magRangeDb_ = 24.0f;
    CoherenceViewMode coherenceMode_ = CoherenceViewMode::Split;
    float coherenceThreshold_ = 0.40f;

    juce::Point<float> mousePos_{-1.0f, -1.0f};
    bool mouseInside_ = false;
    bool hasPinnedCursor_ = false;
    double pinnedFreqHz_ = 1000.0;

    // Preallocated mutable scratch paths to prevent dynamic heap reallocations in paint()
    mutable juce::Path scratchPathMain_;
    mutable juce::Path scratchPathH2_;
    mutable juce::Path scratchPathSnapA_;
    mutable juce::Path scratchPathSnapB_;
    mutable juce::Path scratchPathFill_;
    mutable juce::Path scratchCohBand0_;
    mutable juce::Path scratchCohBand1_;
    mutable juce::Path scratchCohBand2_;
    mutable juce::Path scratchCohBlanked_;
};

} // namespace ui
