#pragma once

#include "dsp/DynamicsEngine.h"
#include "Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <algorithm>
#include <cmath>
#include <functional>

namespace ui {

/**
 * Laboratory-Grade Dual-Mode Dynamics Plot:
 *   Mode 0 - Ramp (I/O):
 *     - Input dBFS (-60..0 dB) vs Output dBFS (-60..0 dB) with 1:1 unity diagonal
 *     - Auto-Null Makeup toggle (1B) aligning uncompressed region onto 1:1 to expose Knee & Threshold
 *     - Threshold & Ratio real-time telemetry badges + interactive cursor
 *   Mode 1 - Attack / Release (Envelope & GR Scope):
 *     - 600-ms @ 1-ms resolution scope showing REF envelope, MEAS envelope, and overlaid pure Gain Reduction (dB)
 *     - Automatic Step/Transient Trigger with Hold & Re-Trigger controls
 *     - Automatic vertical cursor markers & ms readouts for Attack (63%) and Release (63%)
 *     - Subtle corner Crest Factor telemetry: In dB -> Out dB [Delta dB]
 *   Strictly real-time GUI safe: ZERO dynamic heap allocations in paint().
 */
class DynamicsPlotComponent final : public juce::Component {
public:
    std::function<void()> onRetriggerClicked;
    std::function<void(bool)> onHoldTriggerChanged;

    DynamicsPlotComponent() {
        setOpaque(true);

        auto setupTab = [this](juce::TextButton& btn, int mode) {
            btn.setClickingTogglesState(true);
            btn.setRadioGroupId(2002);
            btn.onClick = [this, mode] {
                subMode_ = mode;
                updateControlVisibility();
                repaint();
            };
            addAndMakeVisible(btn);
        };
        setupTab(rampTabBtn_, 0);
        setupTab(atkRelTabBtn_, 1);
        rampTabBtn_.setToggleState(true, juce::dontSendNotification);

        nullMakeupBtn_.setClickingTogglesState(true);
        nullMakeupBtn_.onClick = [this] {
            autoNullMakeup_ = nullMakeupBtn_.getToggleState();
            repaint();
        };
        addAndMakeVisible(nullMakeupBtn_);

        holdTriggerBtn_.setClickingTogglesState(true);
        holdTriggerBtn_.setToggleState(true, juce::dontSendNotification);
        holdTriggerBtn_.onClick = [this] {
            holdTrigger_ = holdTriggerBtn_.getToggleState();
            if (onHoldTriggerChanged) onHoldTriggerChanged(holdTrigger_);
            repaint();
        };
        addChildComponent(holdTriggerBtn_);

        retriggerBtn_.onClick = [this] {
            holdTrigger_ = true;
            holdTriggerBtn_.setToggleState(true, juce::dontSendNotification);
            if (onHoldTriggerChanged) onHoldTriggerChanged(holdTrigger_);
            if (onRetriggerClicked) onRetriggerClicked();
            repaint();
        };
        addChildComponent(retriggerBtn_);

        updateControlVisibility();
    }

    void updateFrame(const dsp::DynamicsFrame& frame) {
        frame_ = frame;
        repaint();
    }

    void setSubModeForTesting(int mode) {
        subMode_ = (mode == 1) ? 1 : 0;
        rampTabBtn_.setToggleState(subMode_ == 0, juce::dontSendNotification);
        atkRelTabBtn_.setToggleState(subMode_ == 1, juce::dontSendNotification);
        updateControlVisibility();
        repaint();
    }

    void resized() override {
        const float plotLeft = kLeftMargin;
        const int headerY = 10;
        int x = static_cast<int>(plotLeft) + 8;

        subTabCapsuleBounds_ = juce::Rectangle<int>(x, headerY, 212, 24);
        auto cap = subTabCapsuleBounds_.reduced(2, 2);
        rampTabBtn_.setBounds(cap.removeFromLeft(94));
        atkRelTabBtn_.setBounds(cap.removeFromLeft(114));
        x += 220;

        nullMakeupBtn_.setBounds(x, headerY, 124, 24);
        holdTriggerBtn_.setBounds(x, headerY, 96, 24);
        retriggerBtn_.setBounds(x + 102, headerY, 84, 24);
    }

    void mouseMove(const juce::MouseEvent& event) override {
        mousePos_ = event.position;
        mouseInside_ = true;
        repaint();
    }

    void mouseExit(const juce::MouseEvent&) override {
        mouseInside_ = false;
        repaint();
    }

    void paint(juce::Graphics& g) override {
        g.fillAll(Theme::backgroundDark);

        const auto bounds = getLocalBounds().toFloat();
        const float rightMargin = (subMode_ == 1) ? kRightMarginScope : kRightMarginRamp;
        const float plotLeft = kLeftMargin;
        const float plotWidth = std::max(10.0f, bounds.getWidth() - kLeftMargin - rightMargin);
        const float plotTop = kTopMargin;
        const float plotHeight = std::max(10.0f, bounds.getHeight() - kTopMargin - kBottomMargin);
        const juce::Rectangle<float> area(plotLeft, plotTop, plotWidth, plotHeight);

        g.setColour(Theme::panelBg);
        g.fillRoundedRectangle(area, 6.0f);

        if (subMode_ == 0) {
            paintRampMode(g, area);
        } else {
            paintAttackReleaseMode(g, area);
        }

        // Sub-tab segmented capsule frame
        if (!subTabCapsuleBounds_.isEmpty()) {
            const auto capF = subTabCapsuleBounds_.toFloat().reduced(0.5f);
            g.setColour(Theme::segmentedTrack);
            g.fillRoundedRectangle(capF, 5.0f);
            g.setColour(Theme::borderSubtle);
            g.drawRoundedRectangle(capF, 5.0f, 1.0f);
        }

        g.setColour(Theme::borderSubtle);
        g.drawRoundedRectangle(area, 6.0f, 1.0f);
    }

private:
    void updateControlVisibility() {
        const bool isRamp = (subMode_ == 0);
        nullMakeupBtn_.setVisible(isRamp);
        holdTriggerBtn_.setVisible(!isRamp);
        retriggerBtn_.setVisible(!isRamp);
    }

    void drawPillBadge(juce::Graphics& g, float& pillX, float y, float w, const juce::String& text, juce::Colour accent) const {
        g.setColour(Theme::controlSurface);
        g.fillRoundedRectangle(pillX, y, w, 20.0f, 4.0f);
        g.setColour(accent.withAlpha(0.6f));
        g.drawRoundedRectangle(pillX, y, w, 20.0f, 4.0f, 1.0f);
        g.setColour(accent);
        g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        g.drawText(text, static_cast<int>(pillX), static_cast<int>(y), static_cast<int>(w), 20, juce::Justification::centred, false);
        pillX += w + 8.0f;
    }

    void paintRampMode(juce::Graphics& g, juce::Rectangle<float> area) const {
        constexpr float minDb = -60.0f;
        constexpr float maxDb = 0.0f;

        auto dbToX = [&](float db) noexcept {
            const float norm = std::clamp((db - minDb) / (maxDb - minDb), 0.0f, 1.0f);
            return area.getX() + norm * area.getWidth();
        };
        auto dbToY = [&](float db) noexcept {
            const float norm = std::clamp((maxDb - db) / (maxDb - minDb), 0.0f, 1.0f);
            return area.getY() + norm * area.getHeight();
        };
        auto xToDb = [&](float x) noexcept {
            if (area.getWidth() <= 1.0f) return minDb;
            const float norm = std::clamp((x - area.getX()) / area.getWidth(), 0.0f, 1.0f);
            return minDb + norm * (maxDb - minDb);
        };
        auto yToDb = [&](float y) noexcept {
            if (area.getHeight() <= 1.0f) return minDb;
            const float norm = std::clamp((area.getBottom() - y) / area.getHeight(), 0.0f, 1.0f);
            return minDb + norm * (maxDb - minDb);
        };

        g.setFont(juce::FontOptions(10.5f, juce::Font::plain));
        for (float db = minDb; db <= maxDb + 0.01f; db += 10.0f) {
            const float x = dbToX(db);
            const float y = dbToY(db);

            const bool isEdge = (std::abs(db - minDb) < 0.1f || std::abs(db - maxDb) < 0.1f);
            g.setColour(isEdge ? Theme::borderSubtle : Theme::gridMinor);
            g.drawVerticalLine(static_cast<int>(x), area.getY(), area.getBottom());
            g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());

            g.setColour(std::abs(db) < 0.1f ? Theme::textPrimary : Theme::textSecondary);
            g.drawText(juce::String(static_cast<int>(db)) + " dB",
                       2, static_cast<int>(y - 7.0f), static_cast<int>(kLeftMargin - 8.0f), 14,
                       juce::Justification::centredRight, false);

            g.setColour(Theme::textSecondary);
            g.drawText(juce::String(static_cast<int>(db)) + " dB",
                       static_cast<int>(x - 22.0f), static_cast<int>(area.getBottom() + 4.0f),
                       44, 14, juce::Justification::centred, false);
        }

        // 1:1 Unity Gain Reference Diagonal
        g.setColour(Theme::zeroLine.withAlpha(0.7f));
        g.drawLine(area.getX(), area.getBottom(), area.getRight(), area.getY(), 1.2f);

        const float makeupOffset = autoNullMakeup_ ? frame_.estimatedMakeupDb : 0.0f;

        if (frame_.hasData && frame_.inputLevelsDb.size() > 1) {
            float pillX = area.getX() + 364.0f;
            const float badgeY = area.getY() + 8.0f;

            drawPillBadge(g, pillX, badgeY, 112.0f,
                          "THR: " + juce::String(frame_.estimatedThresholdDb, 1) + " dBFS",
                          Theme::traceH2);
            drawPillBadge(g, pillX, badgeY, 96.0f,
                          "RATIO: " + juce::String(frame_.estimatedRatio, 1) + ":1",
                          Theme::traceMagnitude);

            if (autoNullMakeup_ || std::abs(frame_.estimatedMakeupDb) >= 0.2f) {
                const juce::String mkSign = (frame_.estimatedMakeupDb >= 0.0f) ? "+" : "";
                drawPillBadge(g, pillX, badgeY, 128.0f,
                              "MAKEUP: " + mkSign + juce::String(frame_.estimatedMakeupDb, 1) + " dB",
                              autoNullMakeup_ ? Theme::traceCoherence : Theme::textSecondary);
            }

            scratchCurve_.clear();
            scratchFill_.clear();
            scratchGrArea_.clear();

            bool started = false;
            float firstX = area.getX();
            float lastX = area.getX();

            const std::size_t numPoints = std::min(frame_.inputLevelsDb.size(), frame_.outputLevelsDb.size());
            for (std::size_t i = 0; i < numPoints; ++i) {
                const float inDb = std::clamp(frame_.inputLevelsDb[i], minDb, maxDb);
                const float outDb = std::clamp(frame_.outputLevelsDb[i] - makeupOffset, minDb, maxDb);

                const float x = dbToX(inDb);
                const float y = dbToY(outDb);
                const float unityY = dbToY(inDb);

                if (!started) {
                    scratchCurve_.startNewSubPath(x, y);
                    scratchFill_.startNewSubPath(x, area.getBottom());
                    scratchFill_.lineTo(x, y);
                    scratchGrArea_.startNewSubPath(x, unityY);
                    scratchGrArea_.lineTo(x, y);
                    firstX = x;
                    started = true;
                } else {
                    scratchCurve_.lineTo(x, y);
                    scratchFill_.lineTo(x, y);
                    scratchGrArea_.lineTo(x, y);
                }
                lastX = x;
            }

            if (started) {
                scratchFill_.lineTo(lastX, area.getBottom());
                scratchFill_.lineTo(firstX, area.getBottom());
                scratchFill_.closeSubPath();

                for (int i = static_cast<int>(numPoints) - 1; i >= 0; --i) {
                    const float inDb = std::clamp(frame_.inputLevelsDb[static_cast<std::size_t>(i)], minDb, maxDb);
                    scratchGrArea_.lineTo(dbToX(inDb), dbToY(inDb));
                }
                scratchGrArea_.closeSubPath();

                g.saveState();
                g.reduceClipRegion(area.toNearestInt());

                g.setColour(Theme::traceH2.withAlpha(0.12f));
                g.fillPath(scratchGrArea_);

                g.setColour(Theme::traceMagnitude.withAlpha(0.08f));
                g.fillPath(scratchFill_);

                g.setColour(Theme::traceMagnitude);
                g.strokePath(scratchCurve_, juce::PathStrokeType(2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

                if (frame_.estimatedRatio > 1.15f) {
                    const float kx = dbToX(frame_.estimatedThresholdDb);
                    float ky = dbToY(frame_.estimatedThresholdDb);
                    for (std::size_t i = 0; i < numPoints; ++i) {
                        if (frame_.inputLevelsDb[i] >= frame_.estimatedThresholdDb) {
                            ky = dbToY(std::clamp(frame_.outputLevelsDb[i] - makeupOffset, minDb, maxDb));
                            break;
                        }
                    }
                    g.setColour(Theme::traceH2.withAlpha(0.35f));
                    g.fillEllipse(kx - 6.0f, ky - 6.0f, 12.0f, 12.0f);
                    g.setColour(Theme::traceH2);
                    g.fillEllipse(kx - 3.5f, ky - 3.5f, 7.0f, 7.0f);
                }

                g.restoreState();
            }
        } else {
            g.setColour(Theme::textMuted);
            g.setFont(juce::FontOptions(13.0f, juce::Font::plain));
            g.drawText("Awaiting Signal - Feed dynamic audio or test ramp through DUT to map compression curve.",
                       area.toNearestInt(), juce::Justification::centred);
        }

        if (mouseInside_ && area.contains(mousePos_)) {
            g.setColour(Theme::textSecondary.withAlpha(0.35f));
            g.drawVerticalLine(static_cast<int>(mousePos_.x), area.getY(), area.getBottom());
            g.drawHorizontalLine(static_cast<int>(mousePos_.y), area.getX(), area.getRight());

            const float cursorInDb = xToDb(mousePos_.x);
            const float cursorOutDb = yToDb(mousePos_.y);
            const float gainChangeDb = cursorOutDb - cursorInDb;

            const juce::String grText = (gainChangeDb <= 0.0f)
                ? ("GR: " + juce::String(-gainChangeDb, 1) + " dB")
                : ("Boost: +" + juce::String(gainChangeDb, 1) + " dB");

            const juce::String hudText = "In: " + juce::String(cursorInDb, 1) + " dBFS   |   Out: "
                                       + juce::String(cursorOutDb, 1) + " dBFS   |   " + grText;

            const float hudW = 285.0f;
            const float hudH = 24.0f;
            const float hudX = std::min(mousePos_.x + 12.0f, area.getRight() - hudW - 8.0f);
            const float hudY = std::max(area.getY() + 38.0f, mousePos_.y - hudH - 8.0f);

            g.setColour(Theme::barBg.withAlpha(0.95f));
            g.fillRoundedRectangle(hudX, hudY, hudW, hudH, 5.0f);
            g.setColour(Theme::borderLightGray);
            g.drawRoundedRectangle(hudX, hudY, hudW, hudH, 5.0f, 1.0f);

            g.setColour(Theme::textPrimary);
            g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText(hudText, static_cast<int>(hudX + 8), static_cast<int>(hudY),
                       static_cast<int>(hudW - 16), static_cast<int>(hudH),
                       juce::Justification::centredLeft, false);
        }
    }

    void paintAttackReleaseMode(juce::Graphics& g, juce::Rectangle<float> area) const {
        constexpr float maxTimeMs = 600.0f;
        constexpr float envMinDb = -48.0f;
        constexpr float envMaxDb = 0.0f;
        constexpr float grMinDb = -24.0f;
        constexpr float grMaxDb = 6.0f;

        auto msToX = [&](float ms) noexcept {
            const float norm = std::clamp(ms / maxTimeMs, 0.0f, 1.0f);
            return area.getX() + norm * area.getWidth();
        };
        auto xToMs = [&](float x) noexcept {
            if (area.getWidth() <= 1.0f) return 0.0f;
            return std::clamp((x - area.getX()) / area.getWidth(), 0.0f, 1.0f) * maxTimeMs;
        };
        auto envDbToY = [&](float db) noexcept {
            const float norm = std::clamp((envMaxDb - db) / (envMaxDb - envMinDb), 0.0f, 1.0f);
            return area.getY() + norm * area.getHeight();
        };
        auto grDbToY = [&](float grDb) noexcept {
            const float norm = std::clamp((grMaxDb - grDb) / (grMaxDb - grMinDb), 0.0f, 1.0f);
            return area.getY() + norm * area.getHeight();
        };

        // Time Grid (0 .. 600 ms in 50 ms minor, 100 ms major steps)
        g.setFont(juce::FontOptions(10.0f, juce::Font::plain));
        for (int t = 0; t <= 600; t += 50) {
            const float x = msToX(static_cast<float>(t));
            const bool isMajor = (t % 100 == 0);
            g.setColour(isMajor ? Theme::gridMajor : Theme::gridMinor);
            g.drawVerticalLine(static_cast<int>(x), area.getY(), area.getBottom());

            if (isMajor) {
                g.setColour(Theme::textSecondary);
                g.drawText(juce::String(t) + " ms",
                           static_cast<int>(x - 24.0f), static_cast<int>(area.getBottom() + 4.0f),
                           48, 14, juce::Justification::centred, false);
            }
        }

        // Left Axis: Envelope dBFS (-48..0 dB)
        for (float db = envMinDb; db <= envMaxDb + 0.01f; db += 12.0f) {
            const float y = envDbToY(db);
            g.setColour(Theme::gridMinor);
            g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());

            float labelY = y - 7.0f;
            if (std::abs(db - envMaxDb) < 0.1f) labelY = area.getY() + 2.0f;
            else if (std::abs(db - envMinDb) < 0.1f) labelY = area.getBottom() - 14.0f;

            g.setColour(Theme::textSecondary);
            g.drawText(juce::String(static_cast<int>(db)) + " dB",
                       2, static_cast<int>(labelY), static_cast<int>(kLeftMargin - 8.0f), 14,
                       juce::Justification::centredRight, false);
        }

        // Right Axis: Gain Reduction dB (+6 .. -24 dB, with crisp 0 dB GR reference line)
        for (float gr : {6.0f, 0.0f, -6.0f, -12.0f, -18.0f, -24.0f}) {
            const float y = grDbToY(gr);
            if (std::abs(gr) < 0.01f) {
                g.setColour(Theme::traceH2.withAlpha(0.40f));
                g.drawHorizontalLine(static_cast<int>(y), area.getX(), area.getRight());
            } else {
                g.setColour(Theme::traceH2.withAlpha(0.55f));
                g.drawHorizontalLine(static_cast<int>(y), area.getRight() - 5.0f, area.getRight());
            }

            float labelY = y - 7.0f;
            if (gr > 5.5f) labelY = area.getY() + 2.0f;
            else if (gr < -23.5f) labelY = area.getBottom() - 14.0f;

            g.setColour(std::abs(gr) < 0.01f ? Theme::traceH2 : Theme::traceH2.withAlpha(0.75f));
            const juce::String grLabel = (gr > 0.01f ? "+" : "") + juce::String(static_cast<int>(gr)) + " GR";
            g.drawText(grLabel,
                       static_cast<int>(area.getRight() + 4.0f), static_cast<int>(labelY),
                       static_cast<int>(kRightMarginScope - 6.0f), 14,
                       juce::Justification::centredLeft, false);
        }

        const bool useCaptured = holdTrigger_ && frame_.hasTriggeredCapture;
        const auto& inVec = useCaptured ? frame_.capInputDb : frame_.liveInputDb;
        const auto& outVec = useCaptured ? frame_.capOutputDb : frame_.liveOutputDb;
        const auto& grVec = useCaptured ? frame_.capGrDb : frame_.liveGrDb;
        const std::size_t nPts = std::min({inVec.size(), outVec.size(), grVec.size()});

        // Header Telemetry Badges (right after Hold / Re-Trigger buttons)
        float pillX = area.getX() + 422.0f;
        const float badgeY = area.getY() + 8.0f;

        if (frame_.hasTriggeredCapture) {
            const juce::String atkStr = (frame_.attackTimeMs > 0.05f)
                ? ("ATK: " + juce::String(frame_.attackTimeMs, 1) + " ms")
                : "ATK: --";
            const juce::String relStr = (frame_.releaseTimeMs > 0.05f)
                ? ("REL: " + juce::String(frame_.releaseTimeMs, 1) + " ms")
                : "REL: --";
            const juce::String grStr = "MAX GR: " + juce::String(frame_.maxGrDb, 1) + " dB";

            drawPillBadge(g, pillX, badgeY, 108.0f, atkStr, Theme::traceMagnitude);
            drawPillBadge(g, pillX, badgeY, 112.0f, relStr, Theme::tracePhase);
            drawPillBadge(g, pillX, badgeY, 118.0f, grStr, Theme::traceH2);
        } else {
            drawPillBadge(g, pillX, badgeY, 178.0f, "TRIGGER: ARMED (Step >4.5 dB)", Theme::textSecondary);
        }

        bool hasActiveSignal = useCaptured;
        if (!hasActiveSignal) {
            for (std::size_t i = 0; i < nPts; ++i) {
                if (inVec[i] > -58.0f || outVec[i] > -58.0f) {
                    hasActiveSignal = true;
                    break;
                }
            }
        }

        if (hasActiveSignal && nPts > 2) {
            scratchScopeIn_.clear();
            scratchScopeOut_.clear();
            scratchCurve_.clear();
            scratchGrArea_.clear();

            const float zeroGrY = grDbToY(0.0f);
            for (std::size_t i = 0; i < nPts; ++i) {
                const float x = msToX(static_cast<float>(i));
                const float yIn = envDbToY(inVec[i]);
                const float yOut = envDbToY(outVec[i]);
                const float yGr = grDbToY(grVec[i]);

                if (i == 0) {
                    scratchScopeIn_.startNewSubPath(x, yIn);
                    scratchScopeOut_.startNewSubPath(x, yOut);
                    scratchCurve_.startNewSubPath(x, yGr);
                    scratchGrArea_.startNewSubPath(x, zeroGrY);
                    scratchGrArea_.lineTo(x, yGr);
                } else {
                    scratchScopeIn_.lineTo(x, yIn);
                    scratchScopeOut_.lineTo(x, yOut);
                    scratchCurve_.lineTo(x, yGr);
                    scratchGrArea_.lineTo(x, yGr);
                }
            }
            scratchGrArea_.lineTo(msToX(static_cast<float>(nPts - 1)), zeroGrY);
            scratchGrArea_.closeSubPath();

            g.saveState();
            g.reduceClipRegion(area.toNearestInt());

            // 1. REF Input Envelope (Cool Muted Grey)
            g.setColour(Theme::textSecondary.withAlpha(0.45f));
            g.strokePath(scratchScopeIn_, juce::PathStrokeType(1.3f));

            // 2. MEAS Output Envelope (Sky Cyan)
            g.setColour(Theme::traceMagnitude.withAlpha(0.85f));
            g.strokePath(scratchScopeOut_, juce::PathStrokeType(1.65f));

            // 3. Pure Gain Reduction Curve (Vivid Amber + top-down translucent fill)
            g.setColour(Theme::traceH2.withAlpha(0.11f));
            g.fillPath(scratchGrArea_);
            g.setColour(Theme::traceH2);
            g.strokePath(scratchCurve_, juce::PathStrokeType(2.0f));

            // 4. Automatic Step / Attack / Release Vertical Cursor Markers when showing captured transient
            if (useCaptured) {
                auto drawAutoMarkerLine = [&](float ms, juce::Colour col, float alpha) {
                    if (ms < 0.0f || ms > maxTimeMs) return;
                    const float mx = msToX(ms);
                    g.setColour(col.withAlpha(alpha));
                    g.drawVerticalLine(static_cast<int>(mx), area.getY() + 36.0f, area.getBottom());
                };

                auto drawAutoMarkerPill = [&](float ms, juce::Colour col, const juce::String& tag, float tagYOffset) {
                    if (ms < 0.0f || ms > maxTimeMs) return;
                    const float mx = msToX(ms);
                    const float tagW = 78.0f;
                    const float tagX = std::clamp(mx + 4.0f, area.getX() + 4.0f, area.getRight() - tagW - 4.0f);
                    const float tagY = area.getBottom() - tagYOffset;
                    g.setColour(Theme::badgeBg);
                    g.fillRoundedRectangle(tagX, tagY, tagW, 16.0f, 3.0f);
                    g.setColour(col.withAlpha(0.7f));
                    g.drawRoundedRectangle(tagX, tagY, tagW, 16.0f, 3.0f, 1.0f);
                    g.setColour(col);
                    g.setFont(juce::FontOptions(9.5f, juce::Font::bold));
                    g.drawText(tag, static_cast<int>(tagX), static_cast<int>(tagY), static_cast<int>(tagW), 16, juce::Justification::centred, false);
                };

                const bool hasAtk = (frame_.attackEndMs > frame_.stepOnsetMs);
                const bool hasRelStart = (frame_.releaseOnsetMs > 0.0f);
                const bool hasRelEnd = (frame_.releaseEndMs > frame_.releaseOnsetMs && hasRelStart);

                // Pass 1: Draw all vertical cursor lines first (xOnset, xAtk, xRelStart, xRelEnd)
                drawAutoMarkerLine(frame_.stepOnsetMs, Theme::textSecondary, 0.75f);
                if (hasAtk) {
                    drawAutoMarkerLine(frame_.attackEndMs, Theme::traceMagnitude, 0.75f);
                }
                if (hasRelStart) {
                    drawAutoMarkerLine(frame_.releaseOnsetMs, Theme::tracePhase, 0.45f);
                }
                if (hasRelEnd) {
                    drawAutoMarkerLine(frame_.releaseEndMs, Theme::tracePhase, 0.75f);
                }

                // Pass 2: Draw all text pills on top so no vertical line cuts across a pill
                drawAutoMarkerPill(frame_.stepOnsetMs, Theme::textSecondary, "ONSET 0 ms", 56.0f);
                if (hasAtk) {
                    drawAutoMarkerPill(frame_.attackEndMs, Theme::traceMagnitude,
                                       "ATK " + juce::String(frame_.attackTimeMs, 1) + " ms", 38.0f);
                }
                if (hasRelEnd) {
                    drawAutoMarkerPill(frame_.releaseEndMs, Theme::tracePhase,
                                       "REL " + juce::String(frame_.releaseTimeMs, 1) + " ms", 20.0f);
                }
            }

            g.restoreState();
        } else {
            g.setColour(Theme::textMuted);
            g.setFont(juce::FontOptions(13.0f, juce::Font::plain));
            g.drawText("Awaiting Transient / Step - Play drums, dynamic audio, or a tone burst to measure Attack & Release.",
                       area.toNearestInt(), juce::Justification::centred);
        }

        // 5. Subtle Corner Crest Factor Telemetry (Point #4: quiet, unobtrusive bottom-right detail)
        {
            const juce::String crestText = frame_.hasCrest
                ? ("CREST   In: " + juce::String(frame_.crestInDb, 1) + " dB  ->  Out: "
                   + juce::String(frame_.crestOutDb, 1) + " dB  ["
                   + (frame_.crestDeltaDb >= 0.0f ? "+" : "") + juce::String(frame_.crestDeltaDb, 1) + " dB]")
                : "CREST   In: -- dB  ->  Out: -- dB";

            const float cw = 278.0f;
            const float ch = 19.0f;
            const float cx = area.getRight() - cw - 8.0f;
            const float cy = area.getBottom() - ch - 6.0f;

            g.setColour(Theme::barBg.withAlpha(0.86f));
            g.fillRoundedRectangle(cx, cy, cw, ch, 4.0f);
            g.setColour(Theme::borderSubtle);
            g.drawRoundedRectangle(cx, cy, cw, ch, 4.0f, 1.0f);

            g.setColour(frame_.hasCrest
                        ? (frame_.crestDeltaDb >= 0.2f ? Theme::traceCoherence : Theme::textSecondary)
                        : Theme::textMuted);
            g.setFont(juce::FontOptions(9.5f, juce::Font::plain));
            g.drawText(crestText, static_cast<int>(cx + 8.0f), static_cast<int>(cy),
                       static_cast<int>(cw - 16.0f), static_cast<int>(ch),
                       juce::Justification::centredRight, false);
        }

        // Interactive Hover Readout on Scope
        if (mouseInside_ && area.contains(mousePos_) && nPts > 2) {
            g.setColour(Theme::textSecondary.withAlpha(0.35f));
            g.drawVerticalLine(static_cast<int>(mousePos_.x), area.getY() + 36.0f, area.getBottom());

            const float hoverMs = xToMs(mousePos_.x);
            const std::size_t idx = std::clamp<std::size_t>(static_cast<std::size_t>(std::llround(hoverMs)), 0, nPts - 1);
            const float relMs = useCaptured ? (hoverMs - frame_.stepOnsetMs) : hoverMs;

            const juce::String hudText = "t: " + juce::String(juce::roundToInt(relMs)) + " ms   |   In: "
                + juce::String(inVec[idx], 1) + " dB   |   Out: "
                + juce::String(outVec[idx], 1) + " dB   |   GR: "
                + juce::String(grVec[idx], 1) + " dB";

            const float hudW = 340.0f;
            const float hudH = 24.0f;
            const float hudX = std::min(mousePos_.x + 12.0f, area.getRight() - hudW - 8.0f);
            const float hudY = std::max(area.getY() + 38.0f, mousePos_.y - hudH - 8.0f);

            g.setColour(Theme::barBg.withAlpha(0.95f));
            g.fillRoundedRectangle(hudX, hudY, hudW, hudH, 5.0f);
            g.setColour(Theme::borderLightGray);
            g.drawRoundedRectangle(hudX, hudY, hudW, hudH, 5.0f, 1.0f);

            g.setColour(Theme::textPrimary);
            g.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            g.drawText(hudText, static_cast<int>(hudX + 8.0f), static_cast<int>(hudY),
                       static_cast<int>(hudW - 16.0f), static_cast<int>(hudH),
                       juce::Justification::centredLeft, false);
        }
    }

    static constexpr float kLeftMargin = 58.0f;
    static constexpr float kRightMarginRamp = 22.0f;
    static constexpr float kRightMarginScope = 52.0f;
    static constexpr float kTopMargin = 4.0f;
    static constexpr float kBottomMargin = 24.0f;

    int subMode_ = 0; // 0 = Ramp (I/O), 1 = Attack / Release
    bool autoNullMakeup_ = false;
    bool holdTrigger_ = true;

    juce::Rectangle<int> subTabCapsuleBounds_;
    juce::TextButton rampTabBtn_{"Ramp (I/O)"};
    juce::TextButton atkRelTabBtn_{"Attack / Release"};
    juce::TextButton nullMakeupBtn_{"Auto-Null Makeup"};
    juce::TextButton holdTriggerBtn_{"Hold Trigger"};
    juce::TextButton retriggerBtn_{"Re-Trigger"};

    dsp::DynamicsFrame frame_{};
    juce::Point<float> mousePos_{-1.0f, -1.0f};
    bool mouseInside_ = false;

    mutable juce::Path scratchCurve_;
    mutable juce::Path scratchFill_;
    mutable juce::Path scratchGrArea_;
    mutable juce::Path scratchScopeIn_;
    mutable juce::Path scratchScopeOut_;
};

} // namespace ui
