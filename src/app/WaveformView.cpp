#include "WaveformView.h"

#include <cmath>

namespace aidj::app
{

void WaveformBase::setTrack (std::shared_ptr<const audio::DecodedTrack> t, std::shared_ptr<const core::TrackAnalysis> a)
{
    if (t == track && a == analysis)
        return;
    track = std::move (t);
    analysis = std::move (a);
    trackChanged();
    repaint();
}

void WaveformBase::setState (double positionSeconds, const WaveformMarkers& m)
{
    position = positionSeconds;
    markers = m;
    repaint();
}

void WaveformBase::drawColumn (juce::Graphics& g, float x, float width, float top, float height, double b0, double b1) const
{
    if (track == nullptr || track->waveform.empty())
        return;
    const auto& w = track->waveform;
    const auto n = static_cast<double> (w.size());
    if (b1 <= 0.0 || b0 >= n)
        return;
    auto i0 = static_cast<std::size_t> (std::max (0.0, std::floor (b0)));
    auto i1 = static_cast<std::size_t> (std::min (n, std::max (std::ceil (b1), b0 + 1.0)));
    float peak = 0.0f, low = 0.0f, mid = 0.0f, high = 0.0f;
    for (auto i = i0; i < i1; ++i)
    {
        peak = std::max (peak, w.peak[i]);
        low = std::max (low, w.low[i]);
        mid = std::max (mid, w.mid[i]);
        high = std::max (high, w.high[i]);
    }
    const auto centre = top + height * 0.5f;
    const auto half = height * 0.5f;
    // Peak envelope tinted by the dominant band, with band RMS layers on top.
    const auto total = std::max (1.0e-6f, low + mid + high);
    const auto tint = Colours::waveLow.withMultipliedAlpha (low / total)
                          .interpolatedWith (Colours::waveMid, mid / total * 0.8f)
                          .interpolatedWith (Colours::waveHigh, high / total * 0.6f);
    g.setColour (tint.withAlpha (0.55f));
    const auto ph = std::min (1.0f, peak) * half;
    g.fillRect (x, centre - ph, width, ph * 2.0f);
    auto layer = [&] (float value, juce::Colour c, float scale)
    {
        const auto h = std::min (1.0f, value * scale) * half;
        g.setColour (c);
        g.fillRect (x, centre - h, width, h * 2.0f);
    };
    layer (low, Colours::waveLow, 1.6f);
    layer (mid, Colours::waveMid.withAlpha (0.85f), 1.9f);
    layer (high, Colours::waveHigh.withAlpha (0.8f), 2.4f);
}

//==============================================================================
void OverviewWaveform::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (bounds, Spacing::radius);
    const auto length = lengthSeconds();
    if (track == nullptr || length <= 0.0)
    {
        g.setColour (Colours::textFaint);
        g.setFont (Fonts::small());
        g.drawText ("No track loaded", getLocalBounds(), juce::Justification::centred);
        return;
    }

    if (! cache.isValid() || cache.getWidth() != getWidth() || cache.getHeight() != getHeight())
    {
        cache = juce::Image (juce::Image::ARGB, std::max (1, getWidth()), std::max (1, getHeight()), true);
        juce::Graphics cg (cache);
        const auto bins = static_cast<double> (track->waveform.size());
        const auto w = static_cast<double> (getWidth());
        for (int x = 0; x < getWidth(); ++x)
            drawColumn (cg, static_cast<float> (x), 1.0f, 2.0f, static_cast<float> (getHeight()) - 4.0f,
                        x / w * bins, (x + 1) / w * bins);
    }

    const auto played = static_cast<float> (position / length) * bounds.getWidth();
    g.drawImageAt (cache, 0, 0);
    g.setColour (Colours::background.withAlpha (0.55f));
    g.fillRect (bounds.withWidth (played));

    auto xFor = [&] (double t) { return static_cast<float> (t / length) * bounds.getWidth(); };
    if (markers.looping)
    {
        g.setColour (Colours::success.withAlpha (0.25f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (markers.loopStart), 0.0f, xFor (markers.loopEnd), bounds.getBottom()));
    }
    // Song structure strip along the bottom (energy-coloured) and mixing points.
    if (analysis != nullptr)
    {
        for (const auto& s : analysis->sections)
        {
            const auto x0 = xFor (s.start), x1 = xFor (s.end);
            const auto c = Colours::ai.interpolatedWith (Colours::error, static_cast<float> (juce::jlimit (0.0, 1.0, s.energy)));
            g.setColour (c.withAlpha (0.8f));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (x0 + 1.0f, bounds.getBottom() - 6.0f, x1 - 1.0f, bounds.getBottom()));
        }
        for (const auto& p : analysis->mixPoints)
        {
            const auto x = xFor (p.time);
            juce::Path tri;
            if (p.kind == core::MixPointKind::entry)
                tri.addTriangle (x, bounds.getBottom() - 12.0f, x + 6.0f, bounds.getBottom() - 8.0f, x, bounds.getBottom() - 4.0f);
            else
                tri.addTriangle (x, bounds.getBottom() - 12.0f, x - 6.0f, bounds.getBottom() - 8.0f, x, bounds.getBottom() - 4.0f);
            g.setColour ((p.kind == core::MixPointKind::entry ? Colours::success : Colours::error).withAlpha (static_cast<float> (0.4 + 0.6 * p.score)));
            g.fillPath (tri);
        }
    }
    g.setColour (Colours::warning);
    g.fillRect (xFor (markers.mainCue) - 0.5f, 0.0f, 1.5f, bounds.getHeight());
    for (const auto& [slot, t] : markers.hotCues)
    {
        juce::ignoreUnused (slot);
        g.setColour (deckColour);
        const auto x = xFor (t);
        juce::Path tri;
        tri.addTriangle (x - 4.0f, 0.0f, x + 4.0f, 0.0f, x, 6.0f);
        g.fillPath (tri);
    }
    g.setColour (Colours::textPrimary);
    g.fillRect (played - 1.0f, 0.0f, 2.0f, bounds.getHeight());
}

void OverviewWaveform::mouseDown (const juce::MouseEvent& e)
{
    if (onSeek && lengthSeconds() > 0.0 && getWidth() > 0)
        onSeek (juce::jlimit (0.0, lengthSeconds(), e.position.x / static_cast<double> (getWidth()) * lengthSeconds()));
}

void OverviewWaveform::mouseDrag (const juce::MouseEvent& e) { mouseDown (e); }

//==============================================================================
void ScrollingWaveform::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.setColour (Colours::background);
    g.fillRoundedRectangle (bounds, Spacing::radius);
    if (track == nullptr || lengthSeconds() <= 0.0)
    {
        g.setColour (Colours::textFaint);
        g.setFont (Fonts::small());
        g.drawText ("Deck " + label + ": no track", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const auto width = bounds.getWidth();
    const auto secondsPerPixel = windowSeconds / std::max (1.0f, width);
    const auto startTime = position - windowSeconds * 0.5;
    auto xFor = [&] (double t) { return static_cast<float> ((t - startTime) / secondsPerPixel); };

    if (markers.looping)
    {
        g.setColour (Colours::success.withAlpha (0.18f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xFor (markers.loopStart), 0.0f, xFor (markers.loopEnd), bounds.getBottom()));
    }

    // Beat grid behind the waveform: downbeats brighter.
    if (analysis != nullptr && ! analysis->beats.empty())
    {
        const auto& beats = analysis->beats;
        auto it = std::lower_bound (beats.begin(), beats.end(), startTime);
        const auto endTime = startTime + windowSeconds;
        std::size_t downIdx = 0;
        for (; it != beats.end() && *it <= endTime; ++it)
        {
            const auto t = *it;
            bool isDown = false;
            const auto& downs = analysis->downbeats;
            while (downIdx < downs.size() && downs[downIdx] < t - 0.02)
                ++downIdx;
            if (downIdx < downs.size() && std::abs (downs[downIdx] - t) < 0.02)
                isDown = true;
            g.setColour (isDown ? Colours::textMuted.withAlpha (0.7f) : Colours::panelBorder);
            g.fillRect (xFor (t), 0.0f, isDown ? 1.5f : 1.0f, bounds.getHeight());
        }
    }

    const auto binsPerSecond = audio::WaveformData::kBinsPerSecond;
    for (int x = 0; x < static_cast<int> (width); ++x)
    {
        const auto t0 = startTime + x * secondsPerPixel;
        drawColumn (g, static_cast<float> (x), 1.0f, 4.0f, bounds.getHeight() - 8.0f, t0 * binsPerSecond,
                    (t0 + secondsPerPixel) * binsPerSecond);
    }

    // Markers
    g.setColour (Colours::warning);
    g.fillRect (xFor (markers.mainCue) - 1.0f, 0.0f, 2.0f, bounds.getHeight());
    g.setFont (Fonts::label());
    for (const auto& [slot, t] : markers.hotCues)
    {
        const auto x = xFor (t);
        if (x < -20.0f || x > width + 20.0f)
            continue;
        g.setColour (deckColour);
        g.fillRect (x - 0.5f, 0.0f, 1.5f, bounds.getHeight());
        g.fillRoundedRectangle (x, 2.0f, 14.0f, 14.0f, 2.0f);
        g.setColour (Colours::background);
        g.drawText (juce::String (slot), juce::Rectangle<float> (x, 2.0f, 14.0f, 14.0f), juce::Justification::centred);
    }

    // Track start / end shading
    if (startTime < 0.0)
    {
        g.setColour (Colours::panel);
        g.fillRect (bounds.withWidth (xFor (0.0)));
    }
    if (startTime + windowSeconds > lengthSeconds())
    {
        g.setColour (Colours::panel);
        g.fillRect (bounds.withLeft (xFor (lengthSeconds())));
    }

    // Playhead and deck tag
    g.setColour (Colours::textPrimary);
    g.fillRect (bounds.getCentreX() - 1.0f, 0.0f, 2.0f, bounds.getHeight());
    auto tag = juce::Rectangle<float> (4.0f, 4.0f, 18.0f, 16.0f);
    g.setColour (deckColour);
    g.fillRoundedRectangle (tag, 3.0f);
    g.setColour (Colours::background);
    g.setFont (Fonts::label());
    g.drawText (label, tag, juce::Justification::centred);
}

void ScrollingWaveform::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    setWindowSeconds (windowSeconds * (wheel.deltaY > 0 ? 0.8 : 1.25));
}

void ScrollingWaveform::mouseDown (const juce::MouseEvent&)
{
    dragging = true;
    dragStartPosition = position;
}

void ScrollingWaveform::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || getWidth() <= 0)
        return;
    const auto secondsPerPixel = windowSeconds / getWidth();
    const auto target = juce::jlimit (0.0, lengthSeconds(), dragStartPosition - e.getDistanceFromDragStartX() * secondsPerPixel);
    if (onScrub)
        onScrub (target);
}

void ScrollingWaveform::mouseUp (const juce::MouseEvent&) { dragging = false; }

} // namespace aidj::app
