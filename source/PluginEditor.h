#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"

namespace fiverb::ui
{

namespace colours
{
    const juce::Colour background { 0xff141519 };
    const juce::Colour panel      { 0xff1c1e23 };
    const juce::Colour line       { 0xff26282e };
    const juce::Colour lineSoft   { 0xff1f2126 };
    const juce::Colour track      { 0xff33363d };
    const juce::Colour text       { 0xffece8e1 };
    const juce::Colour textSoft   { 0xffc9c4bb };
    const juce::Colour muted      { 0xff9a968e };
    const juce::Colour accent     { 0xfff2a65a };
}

juce::Font font (float height, bool bold = false, float kerning = 0.0f);

class FiverbLookAndFeel : public juce::LookAndFeel_V4
{
public:
    FiverbLookAndFeel();
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float sliderPos, float minPos,
                           float maxPos, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override { return 12; }
};

// One dimension: axis name, [icon + word] ——slider—— [word + icon], value.
class DimensionRow : public juce::Component
{
public:
    DimensionRow (juce::AudioProcessorValueTreeState& state, const juce::String& paramId,
                  const juce::String& axis, const juce::String& lo, const juce::String& hi,
                  const char* loSvg, const char* hiSvg, bool drawDivider);

    void paint (juce::Graphics&) override;
    void resized() override;

    float getValue01() const { return (float) slider.getValue() * 0.01f; }
    std::function<void()> onValueChange;

private:
    struct Columns { juce::Rectangle<int> axis, lo, slider, hi, value; };
    Columns columns() const;

    juce::String axisName, loWord, hiWord;
    bool divider;
    juce::Slider slider;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    std::unique_ptr<juce::Drawable> loLight, loAccent, hiLight, hiAccent;
};

class IconButton : public juce::Button
{
public:
    enum class Kind { previous, next };
    IconButton (Kind k, const juce::String& accessibleName) : juce::Button (accessibleName), kind (k) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
private:
    Kind kind;
};

// Pill-shaped toggle. Shows onText when toggled on, offText otherwise; filled when "active".
class PillToggle : public juce::Button
{
public:
    PillToggle (const juce::String& name, juce::String whenOn, juce::String whenOff, bool filledWhenOn)
        : juce::Button (name), onText (std::move (whenOn)), offText (std::move (whenOff)), filledOn (filledWhenOn)
    { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
private:
    juce::String onText, offText;
    bool filledOn;
};

} // namespace fiverb::ui

class FiverbEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit FiverbEditor (FiverbProcessor&);
    ~FiverbEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    // Everything is laid out at 840x600 inside `content`, then scaled to the window size.
    class Content : public juce::Component
    {
    public:
        explicit Content (FiverbProcessor&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void refresh();

    private:
        void showPresetMenu();
        void stepPreset (int delta);
        juce::String describeRoom() const;

        FiverbProcessor& processor;
        std::vector<std::unique_ptr<fiverb::ui::DimensionRow>> rows;
        fiverb::ui::IconButton prevButton { fiverb::ui::IconButton::Kind::previous, "Previous preset" };
        fiverb::ui::IconButton nextButton { fiverb::ui::IconButton::Kind::next, "Next preset" };
        juce::TextButton presetBox;
        fiverb::ui::PillToggle bypassButton { "Bypass", "BYPASSED", "ON", false };
        fiverb::ui::PillToggle wetButton { "100% wet", "100% WET", "100% WET", true };
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment, wetAttachment;
        juce::String sentence;
    };

    void timerCallback() override;

    fiverb::ui::FiverbLookAndFeel lookAndFeel;
    Content content;
    juce::TooltipWindow tooltips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FiverbEditor)
};
