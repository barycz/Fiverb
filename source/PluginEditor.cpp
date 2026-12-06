#include "PluginEditor.h"
#include "Presets.h"
#include "ui/Icons.h"

#include "GitInfo.h" // generated at build time by cmake/GitInfo.cmake

namespace fiverb::ui
{

static constexpr int kWidth = 840;
static constexpr int kHeight = 600;
static constexpr int kHeaderH = 64;
static constexpr int kFooterH = 56;
static constexpr int kRowH = 76;
static constexpr int kRowGap = 6;
static constexpr int kPad = 24;

juce::Font font (float height, bool bold, float kerning)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain)
                           .withKerningFactor (kerning));
}

static juce::Font monoFont (float height)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), height, juce::Font::plain));
}

// "v0.1.0 · f4c1e30", plus "-dirty" when built with uncommitted changes, so a development
// build always says exactly which source it came from. Just the version without git.
static juce::String buildString()
{
    juce::String s = juce::String ("v") + JucePlugin_VersionString;
    const juce::String commit (FIVERB_GIT_COMMIT);
    if (commit.isNotEmpty())
        s << juce::String::fromUTF8 (" \xc2\xb7 ") << commit << (FIVERB_GIT_DIRTY ? "-dirty" : "");
    return s;
}

static float textWidth (const juce::Font& f, const juce::String& s)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, s, 0.0f, 0.0f);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

static std::unique_ptr<juce::Drawable> makeIcon (const char* svg, juce::Colour colour)
{
    auto xml = juce::XmlDocument::parse (juce::String::fromUTF8 (svg));
    if (xml == nullptr)
        return nullptr;
    auto d = juce::Drawable::createFromSVG (*xml);
    if (d != nullptr)
        d->replaceColour (juce::Colours::white, colour);
    return d;
}

// ---- Look and feel ---------------------------------------------------------------------------

FiverbLookAndFeel::FiverbLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, colours::panel);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, colours::background);
    setColour (juce::TextButton::buttonColourId, colours::panel);
    setColour (juce::TextButton::buttonOnColourId, colours::panel);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::TextButton::textColourOnId, colours::text);
    setColour (juce::ComboBox::outlineColourId, colours::line);
}

void FiverbLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float sliderPos,
                                          float, float, juce::Slider::SliderStyle, juce::Slider& slider)
{
    const float cy = (float) y + (float) h * 0.5f;
    const juce::Rectangle<float> track ((float) x, cy - 3.0f, (float) w, 6.0f);

    g.setColour (colours::track);
    g.fillRoundedRectangle (track, 3.0f);
    g.setColour (colours::accent);
    g.fillRoundedRectangle (track.withRight (juce::jmax (track.getX() + 6.0f, sliderPos)), 3.0f);

    const auto thumb = juce::Rectangle<float> (24.0f, 24.0f).withCentre ({ sliderPos, cy });
    g.setColour (colours::accent);
    g.fillEllipse (thumb);
    g.setColour (colours::background);
    g.fillEllipse (thumb.reduced (1.0f));
    g.setColour (slider.isMouseOverOrDragging() ? juce::Colours::white : colours::text);
    g.fillEllipse (thumb.reduced (5.0f));

    if (slider.hasKeyboardFocus (true))
    {
        g.setColour (colours::accent.withAlpha (0.8f));
        g.drawEllipse (thumb.expanded (3.0f), 1.5f);
    }
}

// ---- Dimension row ---------------------------------------------------------------------------

DimensionRow::DimensionRow (juce::AudioProcessorValueTreeState& state, const juce::String& paramId,
                            const juce::String& axis, const juce::String& lo, const juce::String& hi,
                            const char* loSvg, const char* hiSvg, bool drawDivider)
    : axisName (axis.toUpperCase()), loWord (lo), hiWord (hi), divider (drawDivider)
{
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setTitle (axis + ": " + lo + " to " + hi);
    slider.setVelocityBasedMode (false);
    slider.setMouseDragSensitivity (400);
    slider.onValueChange = [this]
    {
        repaint();
        if (onValueChange) onValueChange();
    };
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, slider);
    if (auto* p = state.getParameter (paramId))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));

    loLight  = makeIcon (loSvg, colours::text);
    loAccent = makeIcon (loSvg, colours::accent);
    hiLight  = makeIcon (hiSvg, colours::text);
    hiAccent = makeIcon (hiSvg, colours::accent);
}

DimensionRow::Columns DimensionRow::columns() const
{
    auto r = getLocalBounds();
    Columns c;
    c.axis   = r.removeFromLeft (84);  r.removeFromLeft (16);
    c.lo     = r.removeFromLeft (136); r.removeFromLeft (16);
    c.value  = r.removeFromRight (32); r.removeFromRight (16);
    c.hi     = r.removeFromRight (136); r.removeFromRight (16);
    c.slider = r;
    return c;
}

void DimensionRow::resized()
{
    slider.setBounds (columns().slider.withSizeKeepingCentre (columns().slider.getWidth(), 32));
}

void DimensionRow::paint (juce::Graphics& g)
{
    const auto c = columns();
    const float v = getValue01();

    g.setFont (font (11.0f, true, 0.16f));
    g.setColour (colours::muted);
    g.drawText (axisName, c.axis, juce::Justification::centredLeft, false);

    // The side the slider leans towards lights up (brighter, then amber); the other fades.
    const float loOpacity = 0.38f + 0.62f * (1.0f - v);
    const float hiOpacity = 0.38f + 0.62f * v;
    const float loWarm = juce::jlimit (0.0f, 1.0f, (0.55f - v) / 0.15f);
    const float hiWarm = juce::jlimit (0.0f, 1.0f, (v - 0.45f) / 0.15f);

    auto drawIcon = [&g] (juce::Drawable* light, juce::Drawable* warm, juce::Rectangle<int> area, float opacity, float warmth)
    {
        const auto a = area.toFloat();
        if (light != nullptr && warmth < 1.0f) light->drawWithin (g, a, juce::RectanglePlacement::centred, opacity * (1.0f - warmth));
        if (warm != nullptr && warmth > 0.0f)  warm->drawWithin (g, a, juce::RectanglePlacement::centred, opacity * warmth);
    };

    const auto wordFont = font (14.0f, true);
    g.setFont (wordFont);

    {   // low end: icon, then word
        auto area = c.lo;
        const auto icon = area.removeFromLeft (36).withSizeKeepingCentre (36, 36);
        area.removeFromLeft (10);
        drawIcon (loLight.get(), loAccent.get(), icon, loOpacity, loWarm);
        g.setColour (colours::text.interpolatedWith (colours::accent, loWarm).withAlpha (loOpacity));
        g.drawText (loWord, area, juce::Justification::centredLeft, false);
    }
    {   // high end: word, then icon
        auto area = c.hi;
        const auto icon = area.removeFromRight (36).withSizeKeepingCentre (36, 36);
        area.removeFromRight (10);
        drawIcon (hiLight.get(), hiAccent.get(), icon, hiOpacity, hiWarm);
        g.setColour (colours::text.interpolatedWith (colours::accent, hiWarm).withAlpha (hiOpacity));
        g.drawText (hiWord, area, juce::Justification::centredRight, false);
    }

    g.setFont (monoFont (12.0f));
    g.setColour (colours::accent);
    g.drawText (juce::String (juce::roundToInt (slider.getValue())), c.value, juce::Justification::centredRight, false);

    if (divider)
    {
        g.setColour (colours::lineSoft);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }
}

// ---- Buttons ---------------------------------------------------------------------------------

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? colours::panel : (highlighted ? colours::panel.brighter (0.05f) : colours::background));
    g.fillRoundedRectangle (b, 8.0f);
    g.setColour (colours::track);
    g.drawRoundedRectangle (b, 8.0f, 1.0f);

    juce::Path p;
    const auto c = b.getCentre();
    if (kind == Kind::previous) { p.startNewSubPath (c.x + 2.5f, c.y - 5.0f); p.lineTo (c.x - 2.5f, c.y); p.lineTo (c.x + 2.5f, c.y + 5.0f); }
    else                        { p.startNewSubPath (c.x - 2.5f, c.y - 5.0f); p.lineTo (c.x + 2.5f, c.y); p.lineTo (c.x - 2.5f, c.y + 5.0f); }
    g.setColour (colours::text);
    g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void PillToggle::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    const bool filled = getToggleState() == filledOn;
    if (filled)
    {
        g.setColour (highlighted ? colours::accent.brighter (0.1f) : colours::accent);
        g.fillRoundedRectangle (b, 8.0f);
    }
    else
    {
        g.setColour (highlighted ? colours::muted : colours::track);
        g.drawRoundedRectangle (b, 8.0f, 1.0f);
    }
    g.setColour (filled ? colours::background : colours::muted);
    g.setFont (font (12.0f, true, 0.08f));
    g.drawText (getToggleState() ? onText : offText, getLocalBounds(), juce::Justification::centred, false);
}

} // namespace fiverb::ui

// ==== Editor ===================================================================================

using namespace fiverb::ui;

FiverbEditor::FiverbEditor (FiverbProcessor& p)
    : AudioProcessorEditor (p), content (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (content);
    content.setBounds (0, 0, kWidth, kHeight);

    setResizable (true, true);
    setResizeLimits (kWidth * 3 / 4, kHeight * 3 / 4, kWidth * 2, kHeight * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) kWidth / (double) kHeight);
    setSize (kWidth, kHeight);

    startTimerHz (15);
}

FiverbEditor::~FiverbEditor()
{
    setLookAndFeel (nullptr);
}

void FiverbEditor::paint (juce::Graphics& g) { g.fillAll (colours::background); }

void FiverbEditor::resized()
{
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kWidth));
}

void FiverbEditor::timerCallback() { content.refresh(); }

// ---- Content ---------------------------------------------------------------------------------

FiverbEditor::Content::Content (FiverbProcessor& p) : processor (p)
{
    struct RowDef { const char* axis; const char* lo; const char* hi; const char* loSvg; const char* hiSvg; };
    const RowDef defs[5] = {
        { "Space",    "Closet", "Cathedral", fiverb::icons::closet,   fiverb::icons::cathedral },
        { "Surface",  "Velvet", "Glass",     fiverb::icons::velvet,   fiverb::icons::glass },
        { "Distance", "Near",   "Far",       fiverb::icons::nearIcon, fiverb::icons::farIcon },
        { "Texture",  "Mist",   "Gravel",    fiverb::icons::mist,     fiverb::icons::gravel },
        { "Motion",   "Frozen", "Breathing", fiverb::icons::frozen,   fiverb::icons::breathing },
    };

    for (int i = 0; i < 5; ++i)
    {
        auto row = std::make_unique<DimensionRow> (processor.apvts, FiverbProcessor::kDimensionIds[i],
                                                   defs[i].axis, defs[i].lo, defs[i].hi,
                                                   defs[i].loSvg, defs[i].hiSvg, i < 4);
        row->onValueChange = [this] { refresh(); };
        addAndMakeVisible (*row);
        rows.push_back (std::move (row));
    }

    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (+1); };
    presetBox.onClick  = [this] { showPresetMenu(); };
    presetBox.setTooltip ("Choose a place");
    addAndMakeVisible (prevButton);
    addAndMakeVisible (nextButton);
    addAndMakeVisible (presetBox);

    bypassButton.setTooltip ("Bypass Fiverb");
    wetButton.setTooltip ("Send mode: output only the room, no dry signal");
    addAndMakeVisible (bypassButton);
    addAndMakeVisible (wetButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, FiverbProcessor::kBypassId, bypassButton);
    wetAttachment    = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (processor.apvts, FiverbProcessor::kWetOnlyId, wetButton);

    refresh();
}

void FiverbEditor::Content::resized()
{
    // Header, right side: [<] [preset] [>]   [ON] [100% WET]
    int x = kWidth - kPad;
    const int by = (kHeaderH - 32) / 2;
    wetButton.setBounds (x - 84, by, 84, 32);     x -= 84 + 8;
    bypassButton.setBounds (x - 84, by, 84, 32);  x -= 84 + 16;
    nextButton.setBounds (x - 32, by, 32, 32);    x -= 32 + 8;
    presetBox.setBounds (x - 180, by, 180, 32);   x -= 180 + 8;
    prevButton.setBounds (x - 32, by, 32, 32);

    const int bodyTop = kHeaderH, bodyH = kHeight - kHeaderH - kFooterH;
    const int stackH = 5 * kRowH + 4 * kRowGap;
    int y = bodyTop + (bodyH - stackH) / 2;
    for (auto& r : rows)
    {
        r->setBounds (kPad, y, kWidth - 2 * kPad, kRowH);
        y += kRowH + kRowGap;
    }
}

void FiverbEditor::Content::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    // Dividers
    g.setColour (colours::line);
    g.fillRect (0, kHeaderH - 1, kWidth, 1);
    g.fillRect (0, kHeight - kFooterH, kWidth, 1);

    // Logo: five little faders at different heights — the five dimensions.
    {
        const float ox = (float) kPad, oy = 20.0f;
        const float xs[5] = { 3, 9, 15, 21, 26 }, caps[5] = { 13, 6, 15, 4, 10 };
        for (int i = 0; i < 5; ++i)
        {
            g.setColour (juce::Colour (0xff4a4d55));
            g.drawLine (ox + xs[i], oy + 3, ox + xs[i], oy + 21, 2.0f);
            g.setColour (colours::accent);
            g.fillRoundedRectangle (ox + xs[i] - 2.5f, oy + caps[i], 5.0f, 3.5f, 1.2f);
        }
    }

    // Wordmark: fi·v·erb — the v is where "five" and "reverb" meet.
    {
        const auto f = font (24.0f, true, -0.01f);
        g.setFont (f);
        float x = (float) kPad + 40.0f;
        const juce::Rectangle<float> line (0, 0, 200, (float) kHeaderH);
        auto draw = [&] (const juce::String& s, juce::Colour c)
        {
            g.setColour (c);
            g.drawText (s, line.withX (x), juce::Justification::centredLeft, false);
            x += textWidth (f, s);
        };
        draw ("fi", colours::text);
        draw ("v", colours::accent);
        draw ("erb", colours::text);

        // Tagline, with the build underneath: version and the git commit it was made from.
        const auto text = line.withX (x + 12.0f).withWidth (220);
        g.setFont (font (12.0f));
        g.setColour (colours::muted);
        g.drawText ("reverb in five dimensions", text.translated (0.0f, -7.0f), juce::Justification::centredLeft, false);

        g.setFont (font (10.5f));
        g.setColour (colours::muted.withAlpha (0.6f));
        g.drawText (buildString(), text.translated (0.0f, 8.0f), juce::Justification::centredLeft, false);
    }

    // Footer: the room, in words.
    {
        auto footer = juce::Rectangle<int> (0, kHeight - kFooterH, kWidth, kFooterH).reduced (kPad, 0);
        g.setFont (font (10.0f, true, 0.16f));
        g.setColour (colours::muted);
        g.drawText ("YOU'RE IN", footer.removeFromLeft (72), juce::Justification::centredLeft, false);
        g.setFont (font (15.0f));
        g.setColour (colours::text);
        g.drawFittedText (sentence, footer, juce::Justification::centredLeft, 2, 0.9f);
    }
}

juce::String FiverbEditor::Content::describeRoom() const
{
    static const char* words[5][3] = {
        { "a closet-sized room", "a mid-sized room", "a cathedral-sized room" },
        { "with velvet walls", "with wooden walls", "with glass walls" },
        { "heard up close", "heard from the middle", "heard from the back row" },
        { "misty", "even", "gravelly" },
        { "perfectly still", "gently drifting", "breathing" },
    };
    juce::String w[5];
    for (int i = 0; i < 5; ++i)
    {
        const float v = rows[(size_t) i]->getValue01() * 100.0f;
        w[i] = words[i][v < 34.0f ? 0 : (v < 67.0f ? 1 : 2)];
    }
    return w[0].substring (0, 1).toUpperCase() + w[0].substring (1) + " " + w[1] + ", " + w[2]
         + juce::String (juce::CharPointer_UTF8 (" \xe2\x80\x94 ")) + w[3] + " and " + w[4] + ".";
}

void FiverbEditor::Content::refresh()
{
    const auto newSentence = describeRoom();
    if (newSentence != sentence)
    {
        sentence = newSentence;
        repaint (0, kHeight - kFooterH, kWidth, kFooterH);
    }

    auto name = processor.getProgramName (processor.getCurrentProgram());
    if (processor.isProgramModified())
        name << " *";
    if (presetBox.getButtonText() != name)
        presetBox.setButtonText (name);

    const float alpha = bypassButton.getToggleState() ? 0.4f : 1.0f;
    for (auto& r : rows)
        if (r->getAlpha() != alpha)
            r->setAlpha (alpha);
}

void FiverbEditor::Content::stepPreset (int delta)
{
    const int n = processor.getNumPrograms();
    processor.setCurrentProgram ((processor.getCurrentProgram() + delta + n) % n);
    refresh();
}

void FiverbEditor::Content::showPresetMenu()
{
    juce::PopupMenu menu;
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        menu.addItem (i + 1, processor.getProgramName (i), true, i == processor.getCurrentProgram());

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetBox).withMinimumWidth (180),
                        [safe = juce::Component::SafePointer<Content> (this)] (int result)
                        {
                            if (safe != nullptr && result > 0)
                            {
                                safe->processor.setCurrentProgram (result - 1);
                                safe->refresh();
                            }
                        });
}
