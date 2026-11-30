// v10 : « nouvelle interface » (essai) : memes materiaux que Zephyr (alu bleu nuit, filets de couleur, prisme),
// avec un onglet MATRIX complet, des fleches haut / bas sur les modules du rack et la valeur sous chaque potard.
// Bascule dans SETTINGS > INTERFACE ; l'ancienne interface reste intacte (rien ne change dans le son ni dans les projets).
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace modern
{
inline bool on = false;                                              // nouvelle interface active

inline juce::File prefFile() { return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Foudre Audio").getChildFile ("interface.txt"); }
inline int loadPref() { const auto f = prefFile(); return f.existsAsFile() ? juce::jlimit (0, 1, f.loadFileAsString().trim().getIntValue()) : 0; }
inline void savePref (int v) { const auto f = prefFile(); f.getParentDirectory().createDirectory(); f.replaceWithText (juce::String (v)); }

// le composant (ou un de ses parents) est-il dans une zone de la nouvelle interface ?
inline bool zone (const juce::Component* c)
{
    if (! on) return false;
    for (; c != nullptr; c = c->getParentComponent())
        if (c->getProperties().contains ("modernZone")) return true;
    return false;
}

inline void drawChevron (juce::Graphics& g, juce::Point<float> c, bool up, juce::Colour col)
{
    juce::Path p; const float d = up ? -1.f : 1.f;
    p.startNewSubPath (c.x - 5.f, c.y - 2.5f * d); p.lineTo (c.x, c.y + 2.5f * d); p.lineTo (c.x + 5.f, c.y - 2.5f * d);
    g.setColour (col); g.strokePath (p, juce::PathStrokeType (2.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}
}
