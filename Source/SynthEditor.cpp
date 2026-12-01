#include "SynthEditor.h"
#include <cstdlib>
#include "FoudreAccords.h"
#include <complex>
#include <array>

using namespace zephyr;

namespace { juce::Font bold (float h) { return juce::Font (juce::FontOptions (h, juce::Font::bold)); } }

// ---------------------------------------------------------------- volet de la matrice
namespace
{
struct Fam { const char* title; std::vector<int> items; std::vector<Fam> subs {}; };
// Les menus sont groupes par famille : l'ordre d'affichage n'est pas l'ordre du parametre. L'attachement standard de JUCE se fonde sur la
// position dans la liste ; celui-ci se fonde sur l'identifiant (id = index du parametre + 1).
struct IdComboAttachment
{
    IdComboAttachment (juce::AudioProcessorValueTreeState& a, const juce::String& pid, juce::ComboBox& c)
        : cb (c), att (*a.getParameter (pid), [this] (float v) { cb.setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification); })
    {
        att.sendInitialUpdate();
        cb.onChange = [this] { const int id = cb.getSelectedId(); if (id > 0) att.setValueAsCompleteGesture ((float) (id - 1)); };
    }
    ~IdComboAttachment() { cb.onChange = nullptr; }
    juce::ComboBox& cb; juce::ParameterAttachment att;
};
void addFam (juce::PopupMenu& menu, const Fam& f, const char* const* names)
{
    for (int i : f.items) menu.addItem (i + 1, names[i]);                          // id = index du parametre + 1
    for (const auto& sf : f.subs) { juce::PopupMenu sub; addFam (sub, sf, names); menu.addSubMenu (sf.title, sub); }
}
// menus en sous-menus par module (plus de defilement interminable)
void fillGrouped (juce::ComboBox& cb, const std::vector<Fam>& fams, const char* const* names)
{
    auto* root = cb.getRootMenu();
    root->addItem (1, "-");
    for (const auto& f : fams) { juce::PopupMenu sub; addFam (sub, f, names); root->addSubMenu (f.title, sub); }
}
const std::vector<Fam>& srcFamilies()
{
    static const std::vector<Fam> f { { "LFO", { MsLfo1, MsLfo2, MsLfo3, MsLfo4 } }, { "MACROS", { MsMac1, MsMac2, MsMac3, MsMac4, MsMac5, MsMac6, MsMac7, MsMac8 } },
                                      { "ENVELOPES", { MsEnv, MsAmpEnv, MsEnv3 } }, { "PERFORMANCE", { MsVel, MsWheel, MsKey, MsChanAT, MsPolyAT } }, { "RANDOM", { MsRandom } },
                                      { "ARP LANES", { MsArp1, MsArp2, MsArp3, MsArp4, MsArp5, MsArp6, MsArp7, MsArp8 } } };
    return f;
}
const std::vector<Fam>& dstFamilies()
{
    static const std::vector<Fam> f {
        { "OSCILLATORS", { MdPitch, MdPitch2, MdPw1, MdPw2, MdLvl1, MdMix, MdSub, MdNoise, MdGlide, MdDrift } },
        { "FM / RING / POLY-MOD / FOLD", { MdFm, MdRing, MdPolyMod, MdFold, MdFoldSym } },
        { "FILTER", { MdHpf, MdHpfReso, MdLpf, MdReso, MdMorph, MdFltEnv, MdSat, MdKeyTrack } },
        { "ENVELOPES", {}, { { "AMP ENVELOPE", { MdAmpA, MdAmpD, MdAmpS, MdAmpR } }, { "FILTER ENVELOPE", { MdFltA, MdFltD, MdFltS, MdFltR } } } },
        { "LFO", { MdLfo1Rate, MdLfo2Rate, MdLfo3Rate, MdLfo4Rate } },
        { "ARPEGGIATOR", { MdArpRate, MdArpGate, MdArpSwing, MdArpChance } },
        { "OUTPUT", { MdLevel, MdPan } },
        { "FX RACK", { MdFxMix }, {
            { "STEREO WIDE", { MdWideWidth, MdWideSpread } },
            { "SATURATION", { MdSatDrive, MdSatTone } },
            { "EQ", { MdEqLow, MdEqMid, MdEqAir } },
            { "FILTER", { MdFxHpf, MdFxLpf, MdFxPeak } },
            { "PHASER", { MdPhMix, MdPhRate, MdPhFb } },
            { "COMP", { MdCompAmt } },
            { "ENSEMBLE", { MdEnsMix, MdEnsDepth, MdEnsSpeed } },
            { "STUTTER", { MdStutOn, MdStutMode, MdStutDiv, MdStutFeel, MdStutLen, MdStutDecay, MdStutPitch, MdStutMix } },
            { "DELAY", { MdDlyTime, MdDlyFb, MdDlyMix, MdDlyTone, MdDlyMod } },
            { "REVERB", { MdRevMix, MdRevDecay, MdRevDamp, MdRevSize, MdRevPre, MdRevShimmer, MdRevWidth } } } } };
    return f;
}
}

// ---------------------------------------------------------------- apercu de la forme d'onde du LFO
float LfoView::value (const juce::String& id) const
{
    if (auto* p = apvts.getRawParameterValue (id)) return p->load();
    return 0.f;
}

float LfoView::shapeAt (float ph, int w, float) const
{
    return w == 4 ? 0.f : zephyr::Synth::lfoWave (ph, w, 0.f);
}

void LfoView::timerCallback()
{   // v30 : le S&H affiche les valeurs reellement tirees par le moteur (avant : 4 marches fixes par cycle, sans rapport avec le son)
    const double ms = juce::Time::getMillisecondCounterHiRes();
    if (synth != nullptr)
    {
        const double dt = lastMs > 0.0 ? juce::jlimit (0.0, 0.1, (ms - lastMs) * 0.001) : 0.0;
        if (synth->shownLive[idx].load (std::memory_order_relaxed))
        {
            cyc += (double) synth->lfoHz (idx) * dt;
            hist[hHead] = { cyc, synth->shownSh[idx].load (std::memory_order_relaxed) };
            hHead = (hHead + 1) % kHist; hN = juce::jmin (kHist, hN + 1);
        }
    }
    lastMs = ms;
    if (isShowing()) repaint();
}

void LfoView::paint (juce::Graphics& g)
{   // v7 : l'onde defile comme sur un oscilloscope : le bord droit = maintenant, elle glisse vers la gauche a la vitesse du LFO
    const auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff050506));
    g.fillRect (b);
    g.setColour (juce::Colour (look::T().led).withAlpha (0.16f));
    for (int i = 1; i < 4; ++i) g.drawHorizontalLine ((int) (b.getY() + b.getHeight() * (float) i / 4.f), b.getX() + 2.f, b.getRight() - 2.f);
    for (int i = 1; i < 4; ++i) g.drawVerticalLine ((int) (b.getX() + b.getWidth() * (float) i / 4.f), b.getY() + 2.f, b.getBottom() - 2.f);
    const int w = juce::roundToInt (value (wave));
    const float sl = value (slew);
    auto yOf = [&] (float v) { return b.getCentreY() - v * (b.getHeight() * 0.38f); };
    const bool live = synth != nullptr && synth->shownLive[idx].load (std::memory_order_relaxed);
    const float now = live ? synth->shownPh[idx].load (std::memory_order_relaxed) : 1.f;      // RETRIG sans note : onde immobile
    auto phAt = [&] (float x01) { float ph = now - 1.f + x01; ph -= std::floor (ph); return juce::jlimit (0.f, 0.9999f, ph); };
    juce::Path p;
    const int n = (int) b.getWidth();
    float shNow = 0.f;
    if (w == 4)
    {   // S&H : 4 cycles visibles (une marche par cycle), les vraies valeurs ; le bord droit = maintenant
        juce::ignoreUnused (sl);
        const int first = (hHead - hN + kHist) % kHist;
        int k = 0;                                                                   // indice dans l'historique (du plus ancien au plus recent)
        float v = hN > 0 ? hist[first].v : 0.f;
        for (int i = 0; i <= n; ++i)
        {
            const double cAt = cyc - 4.0 + 4.0 * (double) i / (double) n;
            while (k < hN && hist[(first + k) % kHist].c <= cAt) { v = hist[(first + k) % kHist].v; ++k; }
            const float px = b.getX() + (float) i, py = yOf (v);
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        shNow = hN > 0 ? hist[(hHead - 1 + kHist) % kHist].v : 0.f;
    }
    else
    for (int i = 0; i <= n; ++i)
    {
        const float px = b.getX() + (float) i, py = yOf (shapeAt (phAt ((float) i / (float) n), w, sl));
        if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    g.setColour (juce::Colour (look::T().led).withAlpha (0.3f));
    g.strokePath (p, juce::PathStrokeType (4.f));
    g.setColour (juce::Colour (look::T().led).brighter (0.35f));
    g.strokePath (p, juce::PathStrokeType (1.6f));
    if (live)
    {   // valeur actuelle au bord droit
        const float y = yOf (w == 4 ? shNow : shapeAt (phAt (1.f), w, sl)), x = b.getRight() - 3.f;
        g.setColour (juce::Colour (look::T().led).withAlpha (0.45f)); g.fillEllipse (x - 6.f, y - 6.f, 12.f, 12.f);
        g.setColour (juce::Colours::white); g.fillEllipse (x - 3.f, y - 3.f, 6.f, 6.f);
    }
    g.setColour (juce::Colour (0xffe9e5d8).withAlpha (0.6f));
    g.drawRect (b, 1.2f);
}


// ---------------------------------------------------------------- sequenceur : etiquettes, grille de pas, pistes de modulation
void Tag::paint (juce::Graphics& g)
{
    g.setColour (look::print.withAlpha (0.65f));
    g.setFont (bold (size));
    const int lines = juce::jmax (1, (int) ((float) getHeight() / (size + 3.f)));     // assez haut : le texte passe a la ligne au lieu d'etre coupe
    if (lines > 1) g.drawFittedText (text, getLocalBounds(), just, lines, 0.9f);
    else g.drawText (text, getLocalBounds(), just, true);
}

namespace
{
int paramInt (juce::AudioProcessorValueTreeState& a, const juce::String& id) { if (auto* p = a.getRawParameterValue (id)) return juce::roundToInt (p->load()); return 0; }
juce::Colour ledCol() { return juce::Colour (look::T().led); }
void drawWell (juce::Graphics& g, juce::Rectangle<float> r)
{
    g.setColour (juce::Colour (look::T().screenBg)); g.fillRoundedRectangle (r, 3.f);
    g.setColour (juce::Colour (look::T().accent).withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (0.5f), 3.f, 1.f);
}
// v7 : 16 pas en 4 groupes de 4 (un ecart entre les groupes, comme les temps d'une mesure) ; meme geometrie pour la grille et les pistes
constexpr float kGrpGap = 7.f, kNumH = 16.f;                                    // ecart entre groupes ; hauteur de la ligne des numeros de pas
float stepW (float W) { return (W - 3.f * kGrpGap) / 16.f; }
float stepX (float W, int k) { return (float) k * stepW (W) + (float) (k / 4) * kGrpGap; }
int stepAt (float W, float x) { for (int k = 15; k > 0; --k) if (x >= stepX (W, k) - ((k % 4) == 0 ? kGrpGap * 0.5f : 0.f)) return k; return 0; }
}

StepGrid::StepGrid (ZephyrAudioProcessor& p) : proc (p) { startTimerHz (20); setWantsKeyboardFocus (true); }

void StepGrid::timerCallback()
{
    const int c = proc.arpStepShown.load(), r = paramInt (proc.apvts, "s_seqRec") * 100 + proc.arpPat.recPos.load() + 1000 * paramInt (proc.apvts, "s_arpType");
    if (c != shown || r != recSig) { shown = c; recSig = r; repaint(); }
}

namespace
{
juce::String noteName (int n)
{
    static const char* const nm[12] { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return juce::String (nm[n % 12]) + juce::String (n / 12 - 2);              // do central (60) = C3, comme dans Ableton
}
}

// vitesses dans l'ordre musical (pour la molette) : x1/2, x1, x3/2, x2, x4
static const int kSpeedOrder[zephyr::kNumSpeeds] { 3, 0, 4, 1, 2 };
static int speedRank (int code) { for (int i = 0; i < zephyr::kNumSpeeds; ++i) if (kSpeedOrder[i] == code) return i; return 1; }
static juce::String speedText (int code) { return juce::String::fromUTF8 (code == 3 ? "\xc3\x97\xc2\xbd" : code == 4 ? "\xc3\x97" "3/2" : code == 1 ? "\xc3\x97" "2" : code == 2 ? "\xc3\x97" "4" : "\xc3\x97" "1"); }

void StepGrid::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (speedRow && (float) e.y > mainBottom())                                 // rangee STEP SPEED : la molette passe d'une vitesse a l'autre
    {
        const int k = stepAt ((float) getWidth(), (float) e.x);
        pushUndo (200 + k);
        const int r = juce::jlimit (0, zephyr::kNumSpeeds - 1, speedRank (proc.arpPat.speed[k].load()) + (w.deltaY > 0 ? 1 : -1));
        proc.arpPat.speed[k] = kSpeedOrder[r];
        repaint();
        return;
    }
    if (paramInt (proc.apvts, "s_arpType") != 1 || (float) e.y > mainBottom()) return;
    const int k = stepAt ((float) getWidth(), (float) e.x);
    const int d = (w.deltaY > 0 ? 1 : -1) * (e.mods.isShiftDown() ? 12 : 1);
    pushUndo (100 + k);
    proc.arpPat.transposeStep (k, d);                                              // v5 : un accord se transpose en bloc
    repaint();
}

void StepGrid::paint (juce::Graphics& g)
{   // v7 : numeros lisibles au-dessus des cases, groupes de 4 pas, accent = case plus lumineuse (plus de barre blanche), tete de lecture = cadre blanc
    const float W = (float) getWidth(), cw = stepW (W), mainB = mainBottom();
    const int len = paramInt (proc.apvts, "s_arpLen") + 1;
    const int cur = shown >= 0 ? shown % len : -1;
    const bool seqType = paramInt (proc.apvts, "s_arpType") == 1, recOn = seqType && paramInt (proc.apvts, "s_seqRec") != 0;
    const int recAt = proc.arpPat.recPos.load();
    for (int k = 0; k < 16; ++k)
    {
        const float dim = k < len ? 1.f : 0.3f, x = stepX (W, k);
        const bool sel = selA >= 0 && k >= juce::jmin (selA, selB) && k <= juce::jmax (selA, selB);
        if (sel)
        {   // v7 : pas selectionnes : pastille derriere le numero + trait sous la colonne
            g.setColour (ledCol().withAlpha (0.35f)); g.fillRoundedRectangle (x + 1.f, 0.f, cw - 2.f, kNumH - 1.f, 3.f);
            g.setColour (ledCol().brighter (0.4f)); g.fillRoundedRectangle (x + 3.f, (float) getHeight() - 2.f, cw - 6.f, 2.f, 1.f);
        }
        // numero du pas : le premier de chaque groupe (1, 5, 9, 13) a la couleur des LED
        g.setFont (bold (12.f));
        g.setColour (k == cur || sel ? juce::Colours::white : (k % 4 == 0 ? ledCol().brighter (0.3f) : look::print).withAlpha ((k % 4 == 0 ? 0.95f : 0.6f) * dim));
        g.drawText (juce::String (k + 1), juce::Rectangle<float> (x, 0.f, cw, kNumH - 2.f).toNearestInt(), juce::Justification::centred, false);
        auto cell = juce::Rectangle<float> (x + 2.f, kNumH, cw - 4.f, mainB - kNumH - 2.f);
        const int st = proc.arpPat.step[k].load(), rt = proc.arpPat.ratchet[k].load();
        drawWell (g, cell);
        if (st > 0)
        {
            auto lit = cell.reduced (3.f);
            if (st == 2) { g.setColour (ledCol().withAlpha (0.3f * dim)); g.fillRoundedRectangle (cell.expanded (2.f), 4.f); }     // accent : halo + case vive
            g.setGradientFill (juce::ColourGradient (st == 2 ? ledCol().brighter (0.55f).withAlpha (dim) : ledCol().darker (0.3f).withAlpha (dim), lit.getX(), lit.getY(),
                                                     st == 2 ? ledCol().brighter (0.1f).withAlpha (dim) : ledCol().darker (0.8f).withAlpha (dim), lit.getX(), lit.getBottom(), false));
            g.fillRoundedRectangle (lit, 2.f);
        }
        if (seqType && st > 0)
        {
            int nt[zephyr::kSeqChordMax]; const int nn = proc.arpPat.stepNotes (k, nt);
            g.setColour (juce::Colours::black.withAlpha (0.85f * dim));
            if (nn > 1)                                                             // Chord Seq (v5) : nom de l'accord, et sa note la plus grave en petit
            {
                int lo = nt[0]; for (int q = 1; q < nn; ++q) lo = juce::jmin (lo, nt[q]);
                auto nm = juce::String::fromUTF8 (foudre::accords::nomAccord (nt, nn).c_str());
                if (nm.isEmpty()) nm = noteName (lo) + "+" + juce::String (nn - 1);
                auto tr = cell.toNearestInt().reduced (2, 2);
                g.setFont (bold (13.f)); g.drawFittedText (nm, tr.withTrimmedBottom (tr.getHeight() / 3), juce::Justification::centred, 1, 0.6f);
                g.setFont (bold (10.f)); g.setColour (juce::Colours::black.withAlpha (0.65f * dim));
                g.drawText (juce::String::fromUTF8 (foudre::accords::nomNote (lo)) + juce::String (lo / 12 - 2), tr.withTrimmedTop (tr.getHeight() * 2 / 3), juce::Justification::centred, false);   // basse, en bemols comme le nom de l'accord
            }
            else
            {
                g.setFont (bold (14.f));
                g.drawText (noteName (nt[0]), cell.toNearestInt(), juce::Justification::centred, false);
            }
            if (proc.arpPat.tie[k].load() != 0) { g.setColour (juce::Colours::black.withAlpha (0.8f * dim)); g.fillRoundedRectangle (cell.getRight() - 9.f, cell.getCentreY() - 3.f, 12.f, 6.f, 2.f); }
        }
        const int spd = proc.arpPat.speed[k].load();
        if (spd != 0 && ! speedRow)                                                 // pas a vitesse propre : badge en haut de la case (visible aussi en vue RATCHET)
        {
            auto bd = juce::Rectangle<float> (cell.getRight() - 31.f, cell.getY() + 3.f, 28.f, 14.f);
            g.setColour (juce::Colours::black.withAlpha (0.75f * dim)); g.fillRoundedRectangle (bd, 3.f);
            g.setColour (ledCol().brighter (0.4f).withAlpha (dim)); g.setFont (bold (10.5f));
            g.drawText (speedText (spd), bd.toNearestInt(), juce::Justification::centred, false);
        }
        auto rc = juce::Rectangle<float> (x + 2.f, mainB + 2.f, cw - 4.f, (float) getHeight() - mainB - 4.f);
        drawWell (g, rc);
        if (speedRow)                                                               // vitesse du pas : x1/2, x1, x3/2, x2, x4 (x1 discret, les autres allumes)
        {
            g.setColour (spd != 0 ? ledCol().brighter (0.3f).withAlpha (dim) : look::print.withAlpha (0.4f * dim));
            g.setFont (bold (spd != 0 ? 15.f : 12.f));
            g.drawText (speedText (spd), rc.toNearestInt(), juce::Justification::centred, false);
        }
        else                                                                        // ratchet : 1 a 4 points
            for (int d = 0; d < 4; ++d)
            {
                const float px = rc.getX() + rc.getWidth() * (0.2f + 0.2f * (float) d), py = rc.getCentreY();
                g.setColour (d < rt && st > 0 ? ledCol().withAlpha (dim) : look::print.withAlpha (0.12f * dim));
                g.fillEllipse (px - 3.5f, py - 3.5f, 7.f, 7.f);
            }
        const auto col = juce::Rectangle<float> (x + 1.f, kNumH - 1.f, cw - 2.f, (float) getHeight() - kNumH);
        if (k == cur) { g.setColour (juce::Colours::white.withAlpha (0.9f)); g.drawRoundedRectangle (col, 3.f, 2.f); }
        if (recOn && k == recAt) { g.setColour (juce::Colour (0xffff4a3a)); g.drawRoundedRectangle (col, 3.f, 2.4f); }
    }
}

void StepGrid::apply (const juce::MouseEvent& e, bool first)
{
    const int k = stepAt ((float) getWidth(), (float) e.x);
    if (first) ratchetRow = (float) e.y > mainBottom();
    if (ratchetRow && speedRow)                                                     // clic : vitesse suivante (x1 > x2 > x4 > x1/2 > x3/2), clic droit : x1 ; glisser = meme vitesse sur les pas voisins
    {
        if (first) { const int sp = proc.arpPat.speed[k].load(); paintState = e.mods.isPopupMenu() ? 0 : (sp + 1) % zephyr::kNumSpeeds; }
        proc.arpPat.speed[k] = paintState;
    }
    else if (ratchetRow)
    {
        if (first) { const int r = proc.arpPat.ratchet[k].load(); paintState = e.mods.isPopupMenu() ? 1 : (r % 4) + 1; }
        proc.arpPat.ratchet[k] = paintState;
    }
    else
    {
        if (first) paintState = e.mods.isPopupMenu() ? 0 : (proc.arpPat.step[k].load() + 1) % 3;
        proc.arpPat.step[k] = paintState;
    }
    repaint();
}
void StepGrid::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const int k = stepAt ((float) getWidth(), (float) e.x);
    if ((float) e.y < kNumH || (e.mods.isShiftDown() && (float) e.y <= mainBottom()))
    {   // v7 : selection = clic (ou glisser) sur les numeros, ou MAJ + clic sur les cases ; reclic sur un pas seul selectionne = deselection
        selecting = true;
        if (e.mods.isShiftDown() && selA >= 0) selB = k;
        else if (selA == k && selB == k) { selA = selB = -1; selecting = false; }
        else selA = selB = k;
        repaint();
        return;
    }
    selecting = false;
    pushUndo();
    apply (e, true);
}
void StepGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (selecting) { const int k = stepAt ((float) getWidth(), (float) e.x); if (k != selB) { selB = k; repaint(); } return; }
    apply (e, false);
}

// ---- v7 : historique, duplication, raccourcis clavier
void StepGrid::pushUndo (int coalesce)
{
    auto& h = proc.arpHistory;
    const uint32_t now = juce::Time::getMillisecondCounter();
    if (coalesce >= 0 && coalesce == h.lastKey && now - h.lastMs < 800) { h.lastMs = now; return; }    // molette : un seul pas d'annulation par geste
    h.lastKey = coalesce; h.lastMs = now;
    zephyr::ArpSnapshot sn;
    for (int i = 0; i < zephyr::kArpSteps; ++i) sn.st[i] = proc.arpPat.get (i);
    sn.len = paramInt (proc.apvts, "s_arpLen") + 1;
    h.push (sn);
}

namespace
{
void setPatternLen (ZephyrAudioProcessor& p, int len)
{
    if (auto* prm = p.apvts.getParameter ("s_arpLen")) prm->setValueNotifyingHost (prm->convertTo0to1 ((float) (juce::jlimit (1, 16, len) - 1)));
}
}

void StepGrid::undoRedo (bool redo)
{
    auto& h = proc.arpHistory;
    auto& from = redo ? h.redo : h.undo;
    auto& to   = redo ? h.undo : h.redo;
    if (from.empty()) return;
    zephyr::ArpSnapshot cur;
    for (int i = 0; i < zephyr::kArpSteps; ++i) cur.st[i] = proc.arpPat.get (i);
    cur.len = paramInt (proc.apvts, "s_arpLen") + 1;
    to.push_back (cur);
    const auto sn = from.back(); from.pop_back();
    for (int i = 0; i < zephyr::kArpSteps; ++i) proc.arpPat.put (i, sn.st[i]);
    setPatternLen (proc, sn.len);
    h.lastKey = -1;
    if (auto* u = getParentComponent()) if (auto* panel = u->getParentComponent()) panel->repaint();     // la grille et les pistes
    repaint();
}

void StepGrid::duplicate()
{   // selection : copiee juste apres elle (la selection passe sur la copie : CTRL+D encore = on continue) ; sans selection : tout le motif, longueur doublee
    const int len = paramInt (proc.apvts, "s_arpLen") + 1;
    int a = 0, b = len - 1;
    if (selA >= 0) { a = juce::jmin (selA, selB); b = juce::jmax (selA, selB); }
    const int n = b - a + 1;
    if (b + 1 > 15) return;                                                     // plus de place apres
    pushUndo();
    zephyr::ArpPattern::StepData src[zephyr::kArpSteps];
    for (int i = a; i <= b; ++i) src[i - a] = proc.arpPat.get (i);
    const int end = juce::jmin (15, b + n);
    for (int i = b + 1; i <= end; ++i) proc.arpPat.put (i, src[i - b - 1]);
    if (end + 1 > len) setPatternLen (proc, end + 1);
    if (selA >= 0) { selA = b + 1; selB = end; }
    if (auto* u = getParentComponent()) if (auto* panel = u->getParentComponent()) panel->repaint();
    repaint();
}

bool StepGrid::keyPressed (const juce::KeyPress& key)
{
    const auto m = key.getModifiers();
    const auto c = juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) key.getKeyCode());
    if (m.isCommandDown() && c == 'Z') { undoRedo (m.isShiftDown()); return true; }
    if (m.isCommandDown() && c == 'Y') { undoRedo (true); return true; }
    if (m.isCommandDown() && c == 'D') { duplicate(); return true; }
    if (key == juce::KeyPress::escapeKey && selA >= 0) { selA = selB = -1; repaint(); return true; }
    return false;
}

void StepGrid::randomize()
{
    pushUndo();
    juce::Random r;
    for (int k = 0; k < 16; ++k)
    {
        const float x = r.nextFloat();
        proc.arpPat.step[k] = x < 0.22f ? 0 : (x < 0.42f ? 2 : 1);
        proc.arpPat.ratchet[k] = r.nextFloat() < 0.18f ? 2 + r.nextInt (3) : 1;
    }
    repaint();
}
void StepGrid::clear() { pushUndo(); for (int k = 0; k < 16; ++k) { proc.arpPat.step[k] = 1; proc.arpPat.ratchet[k] = 1; proc.arpPat.speed[k] = 0; } repaint(); }

LaneEditor::LaneEditor (ZephyrAudioProcessor& p, int l) : proc (p), lane (l) { startTimerHz (20); setWantsKeyboardFocus (true); }

// v10 : que pilote la piste ? reglage continu (barre), choix a crans (le pas affiche son cran) ou tout-ou-rien (case allumee / eteinte)
LaneEditor::Kind LaneEditor::kind() const
{
    static const juce::StringArray stutMode { "REPEAT", "REv10SE", "GATE", "OFFBEAT" };
    static const juce::StringArray stutDiv  { "1 BAR", "1/2", "1/4", "1/8", "1/16", "1/32", "1/64" };
    static const juce::StringArray stutFeel { "STR", "TRI", "DOT" };
    const int d = paramInt (proc.apvts, "s_lane" + juce::String (lane + 1) + "Dst");
    if (d == MdStutOn)   return { 1, 2, nullptr, {} };
    if (d == MdStutMode) return { 2, 4, &stutMode, "stutMode" };
    if (d == MdStutDiv)  return { 2, 7, &stutDiv, "stutDiv" };
    if (d == MdStutFeel) return { 2, 3, &stutFeel, "stutFeel" };
    return { 0, 0, nullptr, {} };
}

// geometrie : 16 cases carrees, groupes de 4 bien separes (1, 5, 9, 13 marques au-dessus)
juce::Rectangle<float> LaneEditor::cellRect (int k) const
{
    const float gG = 14.f, gap = 4.f, top = 13.f;
    const float cs = juce::jmax (8.f, juce::jmin ((float) getHeight() - top - 2.f, ((float) getWidth() - 3.f * gG - 15.f * gap) / 16.f));
    const float total = 16.f * cs + 15.f * gap + 3.f * gG;
    const float x0 = ((float) getWidth() - total) * 0.5f;
    return { x0 + (float) k * (cs + gap) + (float) (k / 4) * gG, top + ((float) getHeight() - top - cs) * 0.5f, cs, cs };
}

int LaneEditor::cellAt (float x) const
{
    int best = 0; float bd = 1.0e9f;
    for (int k = 0; k < 16; ++k) { const float d = std::abs (cellRect (k).getCentreX() - x); if (d < bd) { bd = d; best = k; } }
    return best;
}

void LaneEditor::paint (juce::Graphics& g)
{
    const int len = paramInt (proc.apvts, "s_lane" + juce::String (lane + 1) + "Len") + 1;
    const int cur = shown >= 0 ? shown % len : -1;
    const auto kd = kind();
    for (int q = 1; q < 4; ++q)                                                       // separation des groupes de 4
    {
        const float x = (cellRect (q * 4 - 1).getRight() + cellRect (q * 4).getX()) * 0.5f;
        g.setColour (look::print.withAlpha (0.18f)); g.fillRect (x - 0.5f, 4.f, 1.f, (float) getHeight() - 8.f);
    }
    for (int k = 0; k < 16; ++k)
    {
        const auto c = cellRect (k);
        const float dim = k < len ? 1.f : 0.3f, v = proc.arpPat.lane[lane][k].load();
        if (k % 4 == 0)                                                              // debut de groupe : numero et filet de couleur
        {
            g.setColour (ledCol().withAlpha (0.9f * dim)); g.fillRect (c.getX(), c.getY() - 4.f, c.getWidth(), 2.f);
            g.setFont (bold (10.f)); g.setColour (ledCol().brighter (0.3f).withAlpha (dim));
            g.drawText (juce::String (k + 1), (int) c.getX(), 0, (int) c.getWidth(), 10, juce::Justification::centredLeft, false);
        }
        drawWell (g, c);
        const auto in = c.reduced (2.5f);
        if (kd.type == 1)                                                            // tout ou rien
        {
            if (v >= 0.5f) { g.setColour (ledCol().withAlpha (dim)); g.fillRoundedRectangle (in, 2.5f); g.setColour (juce::Colours::white.withAlpha (0.35f * dim)); g.fillRect (in.getX(), in.getY(), in.getWidth(), 1.5f); }
        }
        else if (kd.type == 2)                                                       // choix : le cran qui jouera
        {
            const int n = kd.n, step = juce::jlimit (0, n - 1, juce::roundToInt (v * (float) (n - 1)));
            const int base = kd.baseId.isNotEmpty() ? paramInt (proc.apvts, kd.baseId) : 0;
            const int idx = juce::jlimit (0, n - 1, base + step);
            g.setColour (ledCol().withAlpha ((step > 0 ? 0.55f : 0.22f) * dim)); g.fillRoundedRectangle (in, 2.5f);
            g.setColour (look::print.withAlpha (dim)); g.setFont (bold (juce::jmin (11.f, c.getWidth() * 0.3f)));
            g.drawFittedText ((*kd.names)[idx], in.toNearestInt(), juce::Justification::centred, 2, 0.7f);
        }
        else if (v > 0.001f)                                                         // continu : la case se remplit
        {
            auto bar = in.withTop (in.getBottom() - in.getHeight() * v);
            g.setGradientFill (juce::ColourGradient (ledCol().brighter (0.3f).withAlpha (dim), bar.getX(), bar.getY(), ledCol().darker (0.5f).withAlpha (dim), bar.getX(), bar.getBottom(), false));
            g.fillRoundedRectangle (bar, 2.f);
            g.setColour (juce::Colours::white.withAlpha (0.5f * dim)); g.fillRect (bar.getX(), bar.getY(), bar.getWidth(), 1.5f);
        }
        if (k == dragCell && kd.type == 0)                                           // valeur exacte pendant le reglage
        {
            g.setColour (look::print); g.setFont (bold (10.f));
            g.drawText (juce::String (juce::roundToInt (v * 100.f)), c.toNearestInt(), juce::Justification::centred, false);
        }
        if (k == cur) { g.setColour (juce::Colours::white.withAlpha (0.9f)); g.drawRoundedRectangle (c.expanded (1.5f), 3.f, 2.f); }
    }
}

void LaneEditor::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    if (grid != nullptr) grid->pushUndo();
    const auto kd = kind();
    const int k = cellAt (e.position.x);
    auto& slot = proc.arpPat.lane[lane][k];
    if (e.mods.isPopupMenu()) { slot = 0.f; paintVal = 0.f; }                      // clic droit : a zero
    else if (kd.type == 1) { paintVal = slot.load() >= 0.5f ? 0.f : 1.f; slot = paintVal; }
    else if (kd.type == 2) { const int n = kd.n, s = juce::roundToInt (slot.load() * (float) (n - 1)); slot = (float) ((s + 1) % n) / (float) (n - 1); }
    else apply (e);
    repaint();
}

void LaneEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto kd = kind();
    if (kd.type == 0) { apply (e); return; }
    if (kd.type == 1 && ! e.mods.isPopupMenu()) { proc.arpPat.lane[lane][cellAt (e.position.x)] = paintVal; repaint(); }   // glisser : peindre le meme etat
}

void LaneEditor::mouseUp (const juce::MouseEvent&) { dragCell = -1; repaint(); }

void LaneEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto kd = kind();
    const int k = cellAt (e.position.x);
    auto& slot = proc.arpPat.lane[lane][k];
    const float dir = (w.deltaY > 0.f) ? 1.f : -1.f;
    if (grid != nullptr) grid->pushUndo (300 + lane * 16 + k);
    if (kd.type == 2) { const int n = kd.n, s = juce::jlimit (0, n - 1, juce::roundToInt (slot.load() * (float) (n - 1)) + (int) dir); slot = (float) s / (float) (n - 1); }
    else if (kd.type == 1) slot = dir > 0.f ? 1.f : 0.f;
    else slot = juce::jlimit (0.f, 1.f, slot.load() + dir * 0.05f);
    repaint();
}

void LaneEditor::apply (const juce::MouseEvent& e)
{
    const int k = cellAt (e.position.x);
    const auto c = cellRect (k);
    float v = 1.f - (e.position.y - c.getY()) / juce::jmax (1.f, c.getHeight());
    v = juce::jlimit (0.f, 1.f, v);
    if (v < 0.04f) v = 0.f;
    proc.arpPat.lane[lane][k] = e.mods.isPopupMenu() ? 0.f : v;
    dragCell = k;
    repaint();
}
void LaneEditor::randomize()
{
    juce::Random r; const auto kd = kind();
    for (int k = 0; k < 16; ++k)
    {
        float v = r.nextFloat() < 0.15f ? 0.f : r.nextFloat();
        if (kd.type == 1) v = r.nextFloat() < 0.4f ? 1.f : 0.f;
        else if (kd.type == 2) v = (float) r.nextInt (kd.n) / (float) (kd.n - 1);
        proc.arpPat.lane[lane][k] = v;
    }
    repaint();
}
void LaneEditor::clear() { for (int k = 0; k < 16; ++k) proc.arpPat.lane[lane][k] = 0.f; repaint(); }


// ---------------------------------------------------------------- ecrans animes, lunettes, flancs en bois
juce::Rectangle<float> drawBezel (juce::Graphics& g, juce::Rectangle<float> b)
{
    const auto& th = look::T();
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (b.expanded (1.f, 1.f).translated (0.f, 1.5f), 5.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (th.capHi).withAlpha (0.9f), b.getX(), b.getY(), juce::Colour (th.capLo), b.getX(), b.getBottom(), false));
    g.fillRoundedRectangle (b, 5.f);
    const auto in = b.reduced (3.5f);
    g.setColour (juce::Colours::black.withAlpha (0.85f)); g.fillRoundedRectangle (in.expanded (0.8f), 3.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff0c0b0a), in.getX(), in.getY(), juce::Colour (0xff050505), in.getX(), in.getBottom(), false));
    g.fillRoundedRectangle (in, 3.f);
    return in.reduced (1.f);
}

void FilterView::paint (juce::Graphics& g)
{
    const auto b = drawBezel (g, getLocalBounds().toFloat());
    const juce::Colour ink = juce::Colour (look::T().scope);
    const int type = juce::roundToInt (v (0)); float lpf = v (1), res = v (2), hpf = v (3), hres = v (4), morph = v (5);
    float fcLive = -1.f, fhLive = -1.f;
    if (syn != nullptr && syn->shownFltLive.load())                                   // v10 : une note joue : la courbe suit le filtre reel (LFO, enveloppe, matrice)
    { fcLive = syn->shownFc.load(); fhLive = syn->shownFh.load(); res = syn->shownRes.load(); hres = syn->shownHRes.load(); morph = syn->shownMorph.load(); }
    g.saveState(); g.reduceClipRegion (b.toNearestInt());
    const float f0 = 20.f, f1 = 20000.f, dbLo = -42.f, dbHi = 24.f;
    auto X = [&] (float hz) { return b.getX() + b.getWidth() * std::log (hz / f0) / std::log (f1 / f0); };
    auto Y = [&] (float db) { return b.getBottom() - b.getHeight() * (juce::jlimit (dbLo, dbHi, db) - dbLo) / (dbHi - dbLo); };
    g.setColour (ink.withAlpha (0.12f));
    for (float hz : { 50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f }) g.drawVerticalLine ((int) X (hz), b.getY(), b.getBottom());
    for (float db : { -36.f, -24.f, -12.f, 0.f, 12.f }) g.drawHorizontalLine ((int) Y (db), b.getX(), b.getRight());
    g.setColour (ink.withAlpha (0.28f)); g.drawHorizontalLine ((int) Y (0.f), b.getX(), b.getRight());
    using C = std::complex<float>;
    const float fc = fcLive > 0.f ? fcLive : 25.f * std::pow (720.f, lpf), fh = fhLive > 0.f ? fhLive : 25.f * std::pow (600.f, hpf);
    const float qL = type == 0 ? 0.6f + std::pow (res, 1.6f) * 9.f : (type == 2 ? 0.55f + std::pow (res, 1.5f) * 7.f : 0.f);
    const float qH = 0.6f + std::pow (hres, 1.6f) * 7.f;
    juce::Path p; const int n = juce::jmax (8, (int) b.getWidth());
    for (int i = 0; i <= n; ++i)
    {
        const float hz = f0 * std::pow (f1 / f0, (float) i / (float) n);
        C s (0.f, hz / fc), H;
        if (type == 1 || type == 3)                                                      // echelle 4 poles a retour (Ladder, Prophet) : le pic se paie en gain de bande passante
        {
            const float kr = type == 3 ? zephyr::sy::proResLaw (res) : res;                   // Prophet : loi de resonance du Prophet-6
            const C p1 = C (1.f) + s, p2 = p1 * p1, G = C (1.f) / (p2 * p2); H = G / (C (1.f) + C (4.f * kr) * G);
        }
        else
        {
            const C lp = C (1.f) / (s * s + s / qL + C (1.f));
            if (type == 2) { const C hp = (s * s) * lp; H = morph < 0.5f ? lp + C (2.f * morph) * hp : C (2.f - 2.f * morph) * lp + hp; }
            else H = lp;
        }
        { const float dN = juce::jlimit (0.f, 1.f, v (6)); const C sE (0.f, hz / 1200.f); H *= C (1.f) + C (4.5f * dN) * (sE / (C (1.f) + sE));      // DRIVE : accent des aigus avant le filtre
          if (type == 1) H *= 1.f + res * (1.2f + 2.3f * dN);
          if (type == 3) H *= 0.75f + zephyr::sy::proResLaw (res) * (0.4f + 1.6f * dN); }                                                                                   // Ladder : le drive compense la perte de graves due au PEAK
        if (hpf > 0.005f || fhLive > 30.f) { const C sh (0.f, hz / fh); H *= (sh * sh) / (sh * sh + sh / qH + C (1.f)); }
        const float db = 20.f * std::log10 (std::abs (H) + 1e-6f);
        const float px = b.getX() + (float) i, py = Y (db);
        if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    juce::Path fill (p); fill.lineTo (b.getRight(), b.getBottom()); fill.lineTo (b.getX(), b.getBottom()); fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (ink.withAlpha (0.38f), 0.f, b.getY(), ink.withAlpha (0.03f), 0.f, b.getBottom(), false)); g.fillPath (fill);
    g.setColour (ink.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (4.f, juce::PathStrokeType::curved));
    g.setColour (ink); g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved));
    g.setColour (ink.withAlpha (0.6f)); g.drawVerticalLine ((int) X (juce::jlimit (f0, f1, fc)), b.getY(), b.getBottom());
    g.setColour (juce::Colour (look::T().print).withAlpha (0.5f)); g.setFont (juce::Font (juce::FontOptions (9.f)));
    for (float hz : { 100.f, 1000.f, 10000.f }) g.drawText (hz >= 1000.f ? juce::String ((int) (hz / 1000.f)) + "k" : juce::String ((int) hz), (int) X (hz) + 2, (int) b.getBottom() - 11, 26, 10, juce::Justification::centredLeft, false);
    g.restoreState();
}

void EnvView::paint (juce::Graphics& g)
{
    const auto b = drawBezel (g, getLocalBounds().toFloat()).reduced (4.f, 5.f);
    const juce::Colour ink = juce::Colour (look::T().scope);
    const float a = juce::jmax (0.03f, v (0)), d = juce::jmax (0.03f, v (1)), s = v (2), r = juce::jmax (0.03f, v (3)), hold = 0.35f;
    const float tot = a + d + hold + r, wa = b.getWidth() * a / tot, wd = b.getWidth() * d / tot, wh = b.getWidth() * hold / tot, wr = b.getWidth() * r / tot;
    const float yTop = b.getY() + 1.f, yBot = b.getBottom() - 1.f, ys = yBot - (yBot - yTop) * s;
    juce::Path p; p.startNewSubPath (b.getX(), yBot);
    const int N = 24;
    for (int i = 1; i <= N; ++i) { const float t = (float) i / N; p.lineTo (b.getX() + wa * t, yBot - (yBot - yTop) * (1.f - std::exp (-4.f * t)) / (1.f - std::exp (-4.f))); }
    const float x1 = b.getX() + wa;
    for (int i = 1; i <= N; ++i) { const float t = (float) i / N; p.lineTo (x1 + wd * t, ys - (ys - yTop) * (std::exp (-4.f * t) - std::exp (-4.f)) / (1.f - std::exp (-4.f))); }
    const float x2 = x1 + wd; p.lineTo (x2 + wh, ys);
    for (int i = 1; i <= N; ++i) { const float t = (float) i / N; p.lineTo (x2 + wh + wr * t, yBot - (yBot - ys) * (std::exp (-4.f * t) - std::exp (-4.f)) / (1.f - std::exp (-4.f))); }
    g.setColour (ink.withAlpha (0.14f));
    for (int i = 1; i < 4; ++i) g.drawHorizontalLine ((int) (b.getY() + b.getHeight() * (float) i / 4.f), b.getX(), b.getRight());
    juce::Path fill (p); fill.lineTo (x2 + wh + wr, yBot); fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (ink.withAlpha (0.35f), 0.f, b.getY(), ink.withAlpha (0.03f), 0.f, b.getBottom(), false)); g.fillPath (fill);
    g.setColour (ink.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (4.f));
    g.setColour (ink); g.strokePath (p, juce::PathStrokeType (1.6f));
    g.setColour (ink.withAlpha (0.35f));
    for (float x : { x1, x2, x2 + wh }) g.drawVerticalLine ((int) x, b.getY(), b.getBottom());
}

void WoodFrame::paint (juce::Graphics& g)
{
    const int H = getHeight(), W = getWidth();
    juce::Random rr (77);
    auto flank = [&] (int x0, bool left)
    {
        const juce::Rectangle<float> r ((float) x0, 0.f, (float) kFlank, (float) H);
        g.setGradientFill (juce::ColourGradient (juce::Colour (look::T().woodA), r.getX(), 0.f, juce::Colour (look::T().woodB), r.getRight(), 0.f, false));
        g.fillRect (r);
        for (int i = 0; i < 90; ++i)                                                         // veines du bois
        {
            const float x = r.getX() + rr.nextFloat() * r.getWidth(), w = 0.5f + rr.nextFloat() * 1.6f;
            juce::Path v; v.startNewSubPath (x, 0.f);
            for (int y = 0; y <= H; y += 40) v.lineTo (x + std::sin ((float) y * 0.013f + x) * 1.6f, (float) y);
            g.setColour ((rr.nextBool() ? juce::Colours::black : juce::Colour (0xffb67a44)).withAlpha (0.05f + 0.1f * rr.nextFloat()));
            g.strokePath (v, juce::PathStrokeType (w));
        }
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.14f), r.getX(), 0.f, juce::Colours::transparentWhite, r.getX() + 6.f, 0.f, false)); g.fillRect (r);
        g.setColour (juce::Colours::black.withAlpha (0.75f)); g.fillRect (left ? r.getRight() - 2.f : r.getX(), 0.f, 2.f, (float) H);           // joint avec la face
        g.setColour (juce::Colour (0xffd9b27a).withAlpha (0.18f)); g.fillRect (left ? r.getRight() - 3.f : r.getX() + 2.f, 0.f, 1.f, (float) H);
        const float cx = r.getCentreX();
        for (float y : { 22.f, (float) H - 22.f })                                           // vis laiton a tete fendue
        {
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillEllipse (cx - 6.f, y - 4.5f, 12.f, 12.f);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff0d99a), cx - 4.f, y - 4.f, juce::Colour (0xff6b5320), cx + 4.f, y + 4.f, false));
            g.fillEllipse (cx - 5.f, y - 5.f, 10.f, 10.f);
            g.setColour (juce::Colours::black.withAlpha (0.7f)); g.drawLine (cx - 3.4f, y + 0.8f, cx + 3.4f, y - 0.8f, 1.3f);
        }
    };
    flank (0, true); flank (W - kFlank, false);
    // rail du haut : fente d'aeration en plaque metal (a droite des onglets)
    const juce::Rectangle<float> vent ((float) W - 360.f, 5.f, 330.f, 20.f);
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle (vent.expanded (1.5f), 4.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2a2724), 0.f, vent.getY(), juce::Colour (0xff12100f), 0.f, vent.getBottom(), false)); g.fillRoundedRectangle (vent, 3.f);
    for (float x = vent.getX() + 8.f; x < vent.getRight() - 6.f; x += 8.f)
    {
        g.setColour (juce::Colours::black); g.fillRoundedRectangle (x, vent.getY() + 4.f, 3.f, vent.getHeight() - 8.f, 1.5f);
        g.setColour (juce::Colours::white.withAlpha (0.07f)); g.fillRect (x + 3.f, vent.getY() + 5.f, 1.f, vent.getHeight() - 10.f);
    }
}

// ---------------------------------------------------------------- panneau synthe
KnobUnit* SynthPanel::knob (juce::Component& parent, const char* id, const juce::String& text, const char* lo, const char* hi)
{
    knobs.push_back (std::make_unique<KnobUnit> (proc.apvts, id, text, lo, hi));
    auto* k = knobs.back().get();
    parent.addAndMakeVisible (*k);
    return k;
}

ModuleUnit* SynthPanel::unit (const juce::String& title)
{
    units.push_back (std::make_unique<ModuleUnit> (nullptr, -1, title, 100, true));
    addAndMakeVisible (*units.back());
    return units.back().get();
}

SynthPanel::SynthPanel (ZephyrAudioProcessor& p, int pg) : proc (p), page (pg)
{
    auto selector = [this] (juce::Component& parent, const char* id, const juce::StringArray& names)
    {
        auto s = std::make_unique<SegmentSelector> (proc.apvts, id, names);
        auto* r = s.get(); parent.addAndMakeVisible (*r); owned.push_back (std::move (s)); return r;
    };
    auto toggle = [this] (juce::Component& parent, const char* id, const char* label)
    {
        auto b = std::make_unique<LedToggle>();
        b->setButtonText (label);
        parent.addAndMakeVisible (*b);
        buttonAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *b));
        auto* r = b.get(); owned.push_back (std::move (b)); return r;
    };
    auto combo = [this] (juce::Component& parent, const char* id)
    {
        auto cb = std::make_unique<juce::ComboBox>();
        if (auto* ch = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id))) cb->addItemList (ch->choices, 1);
        cb->setScrollWheelEnabled (false);
        parent.addAndMakeVisible (*cb);
        comboAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, *cb));
        auto* r = cb.get(); owned.push_back (std::move (cb)); return r;
    };
    // v5 : un seul choix OFF / ARP / SEQ (avant : OFF-ON-LATCH puis ARP-SEQ). SEQ joue meme "ARP" eteint, LATCH est devenu HOLD.
    auto modeSel = [this] (juce::Component& parent)
    {
        auto* ap = &proc.apvts;
        auto s = std::make_unique<FuncSelector> (juce::StringArray { "OFF", "ARP", "SEQ", "LANES" },        // v10 : LANES = pistes de modulation seules, touches normales
            [ap] { return paramInt (*ap, "s_arpType") == 2 ? 3 : paramInt (*ap, "s_arpType") == 1 ? 2 : (paramInt (*ap, "s_arpOn") != 0 ? 1 : 0); },
            [ap] (int m)
            {
                auto put = [ap] (const char* id, float real) { if (auto* q = ap->getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (real)); };
                if (m == 0) { put ("s_arpOn", 0.f); put ("s_arpType", 0.f); put ("s_seqRec", 0.f); }
                else if (m == 1) { if (paramInt (*ap, "s_arpOn") == 0) put ("s_arpOn", 1.f); put ("s_arpType", 0.f); put ("s_seqRec", 0.f); }
                else if (m == 2) { if (paramInt (*ap, "s_arpOn") == 0) put ("s_arpOn", 1.f); put ("s_arpType", 1.f); }
                else { if (paramInt (*ap, "s_arpOn") == 0) put ("s_arpOn", 1.f); put ("s_arpType", 2.f); put ("s_seqRec", 0.f); }
            });
        auto* r = s.get(); parent.addAndMakeVisible (*r); owned.push_back (std::move (s)); return r;
    };
    auto dimmed = [] (juce::Component* c, bool active) { if (c->isEnabled() != active) { c->setEnabled (active); c->setAlpha (active ? 1.f : 0.38f); } };
    // potards alignes verticalement au centre de la zone, a taille fixe
    auto place = [] (juce::Rectangle<int> r, std::vector<KnobUnit*> ks, int x0, int cellW)
    {
        cellW = juce::jmin (cellW, (r.getWidth() - x0) / juce::jmax (1, (int) ks.size()));     // jamais plus large que le module
        int x = r.getX() + x0;
        const int kh = juce::jmin (r.getHeight(), cellW + 28), y = r.getY() + (r.getHeight() - kh) / 2;
        for (auto* k : ks) { k->setBounds (x, y, cellW, kh); x += cellW; }
    };
    const juce::StringArray waves { "SAW", "PULSE", "TRI", "SIN" }, octs { "-2", "-1", "0", "+1", "+2" };
    const juce::StringArray lfoWaves { "SIN", "TRI", "SAW", "SQR", "S&H" };


    // ================================================================ page ARP : arpegiateur / sequenceur + 4 pistes de modulation
    if (page == 1)
    {
        auto& idAtt = idAttachments;
        auto tag = [this] (juce::Component& parent, const juce::String& t, juce::Justification j = juce::Justification::centredLeft, float h = 9.f)
        { auto c = std::make_unique<Tag> (t, j, h); auto* r = c.get(); parent.addAndMakeVisible (*r); owned.push_back (std::move (c)); return r; };
        auto button = [this] (juce::Component& parent, const juce::String& t, std::function<void()> f)
        { auto b = std::make_unique<juce::TextButton> (t); b->onClick = std::move (f); parent.addAndMakeVisible (*b); auto* r = b.get(); owned.push_back (std::move (b)); return r; };
        auto dstCombo = [this, &idAtt] (juce::Component& parent, const char* id)
        {
            auto cb = std::make_unique<juce::ComboBox>();
            fillGrouped (*cb, dstFamilies(), kModDstNames);
            cb->setScrollWheelEnabled (false);
            parent.addAndMakeVisible (*cb);
            idAtt.push_back (std::make_shared<IdComboAttachment> (proc.apvts, id, *cb));
            auto* r = cb.get(); owned.push_back (std::move (cb)); return r;
        };
        // ---- rang 1 : arpegiateur et horloge (meme ordre que la face avant de l'Hydrasynth)
        {
            auto* u = unit ("ARPEGGIATOR  /  SEQUENCER");
            auto* on = modeSel (*u);
            auto* trip = toggle (*u, "s_arpTriplet", "TRIPLET");          // v5 : les triolets sont dans DIVISION ; ce bouton ne reste visible que s'il est allume (ancien projet)
            auto* tap = button (*u, "TAP TEMPO", [this]
            {
                static double last = 0.0, avg = 0.0;
                const double now = juce::Time::getMillisecondCounterHiRes() * 0.001, dt = now - last; last = now;
                if (dt < 0.12 || dt > 2.5) { avg = 0.0; return; }                          // premier tap ou pause trop longue : on repart
                avg = avg <= 0.0 ? dt : 0.5 * avg + 0.5 * dt;
                const double hz = juce::jlimit (0.5, 20.0, 1.0 / avg);                      // 1 tap = 1 pas ; l'horloge passe en mode libre
                if (auto* sy = proc.apvts.getParameter ("s_arpSync")) sy->setValueNotifyingHost (0.f);
                if (auto* rt = proc.apvts.getParameter ("s_arpRate")) rt->setValueNotifyingHost ((float) (std::log (hz / 0.5) / std::log (40.0)));
            });
            auto* dir = knob (*u, "s_arpMode", "MODE");  dir->setChoices ({ "UP", "DOWN", "UP-DN", "PLAYED", "RANDOM", "CONVRG", "CHORD" });
            auto* oct = knob (*u, "s_arpOct", "OCTAVE"); oct->setChoices ({ "1", "2", "3", "4" });
            auto* dirSeg = selector (*u, "s_arpMode", juce::StringArray { "UP", "DOWN", "UP-DN", "PLAYED", "RANDOM", "CONVRG", "CHORD" });   // v10 (nouvelle interface) : boutons, comme la maquette
            auto* octSeg = selector (*u, "s_arpOct", juce::StringArray { "1", "2", "3", "4" });
            auto* t5 = tag (*u, "DIRECTION"); auto* t6 = tag (*u, "OCTAVES");
            auto* hold = toggle (*u, "s_hold", "HOLD");                   // v5 : LATCH et HOLD ne font plus qu'un
            auto* free = toggle (*u, "s_arpFree", "RUN"); auto* thru = toggle (*u, "s_arpThru", "THRU");
            hold->setTooltip ("HOLD : the notes (and the arp / sequence) keep playing after you release the keys");
            free->setTooltip ("RUN : the sequence and the modulation lanes play without holding a key");
            thru->setTooltip ("THRU : the keys you play also sound, on top of the arp / sequence");
            auto* shift = knob (*u, "s_arpShift", "SHIFT"); auto* clus = knob (*u, "s_arpCluster", "CLUSTER");     // mode POLY (rotation sur 4 VCO) : decalages
            auto* tp = tag (*u, "POLY : 4 VCO", juce::Justification::centred);
            auto* t1 = tag (*u, "OFF  /  ARP  /  SEQ"); auto* t4 = tag (*u, "PLAY");
            on->setTooltip ("ARP : plays the keys you hold.  SEQ : plays the stored steps (REC to record them), transposed by the key you play.");
            refreshers.push_back ([=]
            {
                const bool seq = paramInt (proc.apvts, "s_arpType") == 1;
                for (juce::Component* c : { (juce::Component*) dir, (juce::Component*) oct, (juce::Component*) dirSeg, (juce::Component*) octSeg, (juce::Component*) shift, (juce::Component*) clus, (juce::Component*) tp }) dimmed (c, ! seq);
                if (trip->isVisible() != (paramInt (proc.apvts, "s_arpTriplet") != 0)) u->resized();
            });
            u->layoutFn = [=] (juce::Rectangle<int> r)
            {
                for (juce::Component* c : { (juce::Component*) dirSeg, (juce::Component*) octSeg, (juce::Component*) t5, (juce::Component*) t6 }) c->setVisible (modern::on);
                for (juce::Component* c : { (juce::Component*) dir, (juce::Component*) oct }) c->setVisible (! modern::on);
                if (modern::on)                                                   // v10 : la colonne ne montre que ce qui sert au mode choisi (OFF / ARP / SEQ / LANES)
                {
                    const int md = (paramInt (proc.apvts, "s_arpType") == 2 ? 3 : paramInt (proc.apvts, "s_arpType") == 1 ? 2 : (paramInt (proc.apvts, "s_arpOn") != 0 ? 1 : 0));
                    const int x = r.getX(), w = r.getWidth(); int y = r.getY() + 2;
                    for (juce::Component* c : { (juce::Component*) dirSeg, (juce::Component*) octSeg, (juce::Component*) t5, (juce::Component*) t6 }) c->setVisible (false);
                    for (auto* t : { t1, t4 }) t->size = 12.f;
                    t1->text = "MODE";
                    t1->setBounds (x, y, w, 15); on->setBounds (x, y + 18, w, 42); y += 70;
                    dir->setVisible (md == 1); oct->setVisible (md == 1);                // ARP : deux gros potards crantes
                    if (md == 1) { const int dw = (int) ((float) w * 0.58f); dir->setBounds (x - 6, y, dw + 6, 170); oct->setBounds (x + dw, y, w - dw, 170); y += 176; }
                    const bool play = md != 0;
                    t4->setVisible (play); hold->setVisible (play && md != 3); thru->setVisible (play && md != 3); free->setVisible (play);
                    if (play)
                    {
                        t4->setBounds (x, y, w, 15);
                        const int bw = w / 3;
                        if (md == 3) free->setBounds (x, y + 18, w, 34);                 // LANES : seulement RUN (les pistes tournent sans toucher le clavier)
                        else { hold->setBounds (x, y + 18, bw - 4, 34); free->setBounds (x + bw, y + 18, bw - 4, 34); thru->setBounds (x + 2 * bw, y + 18, w - 2 * bw, 34); }
                        y += 62;
                    }
                    trip->setVisible (play && paramInt (proc.apvts, "s_arpTriplet") != 0);
                    tap->setVisible (play);
                    if (trip->isVisible()) { trip->setBounds (x, y, w / 2 - 4, 32); tap->setBounds (x + w / 2 + 4, y, w - w / 2 - 4, 32); }
                    else tap->setBounds (x, y, w, 32);
                    y += 44;
                    for (juce::Component* c : { (juce::Component*) tp, (juce::Component*) shift, (juce::Component*) clus }) c->setVisible (md == 1);
                    if (md == 1) { tp->size = 12.f; tp->setBounds (x, y, 180, 15); shift->setBounds (x, y + 16, 90, 100); clus->setBounds (x + 90, y + 16, 90, 100); }
                    return;
                }
                const int w = r.getWidth(), kw = juce::jmin (112, (int) (w * 0.2f)), sw2 = juce::jmin (66, (int) (w * 0.115f));
                const int dw = kw + 34;                                         // MODE (7 crans nommes) plus large qu'OCTAVE : ses libelles lateraux ont la place
                dir->setBounds (r.getX() - 4, r.getY(), dw, r.getHeight());      oct->setBounds (r.getX() + dw - 2, r.getY(), 2 * kw + 6 - dw, r.getHeight());
                const int sx = r.getX() + 2 * kw + 10;
                tp->setBounds (sx, r.getY(), 2 * sw2, 10);
                shift->setBounds (sx, r.getY() + 12, sw2, r.getHeight() - 12); clus->setBounds (sx + sw2, r.getY() + 12, sw2, r.getHeight() - 12);
                const int rx = sx + 2 * sw2 + 12, rw = r.getRight() - rx, y = r.getY();
                t1->setBounds (rx, y, rw, 10);                                   on->setBounds (rx, y + 12, rw, 34);
                t4->setBounds (rx, y + 52, rw, 10);
                const int bw = rw / 3;
                hold->setBounds (rx, y + 64, bw - 3, 30); free->setBounds (rx + bw, y + 64, bw - 3, 30); thru->setBounds (rx + 2 * bw, y + 64, rw - 2 * bw, 30);
                trip->setVisible (paramInt (proc.apvts, "s_arpTriplet") != 0);     // apres la mise en page du module (qui remontre tout)
                if (trip->isVisible()) { trip->setBounds (rx, y + 102, rw / 2 - 3, 30); tap->setBounds (rx + rw / 2 + 3, y + 102, rw - rw / 2 - 3, 30); }
                else tap->setBounds (rx, y + 102, rw, 30);
            };
        }
        {
            auto* u = unit ("CLOCK  &  FEEL");
            // v5 : DIVISION "Free" = horloge libre, reglee en pas par seconde par le potard HZ (grise quand l'horloge suit le tempo) ;
            // le RATCHET global a rejoint la grille des pas (bouton ALL), les triolets sont dans DIVISION
            auto* rate = knob (*u, "s_arpRate", "HZ"); auto* sync = combo (*u, "s_arpSync");
            auto* chance = knob (*u, "s_arpChance", "CHANCE"); auto* gate = knob (*u, "s_arpGate", "GATE"); auto* swing = knob (*u, "s_arpSwing", "SWING");
            auto* ts = tag (*u, "DIVISION");
            refreshers.push_back ([=] { dimmed (rate, paramInt (proc.apvts, "s_arpSync") == 0); });
            u->layoutFn = [=] (juce::Rectangle<int> r)
            {
                if (modern::on)                                                   // v10 : horloge compacte : division en haut, potards dessous ; LANES : sans GATE ni CHANCE (pas de notes)
                {
                    const int md = (paramInt (proc.apvts, "s_arpType") == 2 ? 3 : paramInt (proc.apvts, "s_arpType") == 1 ? 2 : (paramInt (proc.apvts, "s_arpOn") != 0 ? 1 : 0));
                    ts->setBounds (r.getX(), r.getY(), 120, 10); sync->setBounds (r.getX(), r.getY() + 13, r.getWidth(), 26);
                    chance->setVisible (md != 3); gate->setVisible (md != 3);
                    std::vector<KnobUnit*> ks { rate, swing }; if (md != 3) { ks.push_back (gate); ks.push_back (chance); }
                    const int cw = r.getWidth() / 4, ky = r.getY() + 44;
                    int x = r.getX(); for (auto* k : ks) { k->setBounds (x, ky, cw, r.getBottom() - ky); x += cw; }
                    return;
                }
                ts->setBounds (r.getX(), r.getY(), 80, 10); sync->setBounds (r.getX(), r.getY() + 12, 150, 28);
                const int cw = juce::jmin (100, (r.getWidth() - 170) / 4), x0 = r.getX() + 170;
                int x = x0; for (auto* k : { rate, chance, gate, swing }) { k->setBounds (x, r.getY(), cw, r.getHeight()); x += cw; }
            };
        }
        // ---- rang 2 : pas des notes
        {
            auto* u = unit ("NOTE STEPS  (click : rest / note / accent  -  click numbers : select  -  ctrl+D : duplicate  -  ctrl+Z : undo)");
            auto* len = combo (*u, "s_arpLen");
            auto* grid = new StepGrid (proc); { std::unique_ptr<juce::Component> o (grid); u->addAndMakeVisible (*grid); owned.push_back (std::move (o)); }
            stepGrid = grid;
            auto* rnd = button (*u, "RANDOM", [grid] { grid->randomize(); }); auto* clr = button (*u, "CLEAR", [grid] { grid->clear(); });
            auto* rec = toggle (*u, "s_seqRec", "REC");
            auto stepLen = [this] { return juce::jlimit (1, 16, juce::roundToInt (proc.apvts.getRawParameterValue ("s_arpLen")->load()) + 1); };
            auto* rest = button (*u, "REST", [this, stepLen, grid] { grid->pushUndo(); proc.recGroupClose = true; const int p = juce::jlimit (0, 15, proc.arpPat.recPos.load()); proc.arpPat.step[p] = 0; proc.arpPat.recPos = (p + 1) % stepLen(); grid->repaint(); });
            auto* tie = button (*u, "TIE", [this, stepLen, grid] { grid->pushUndo(); proc.recGroupClose = true; const int p = (proc.arpPat.recPos.load() + stepLen() - 1) % stepLen(); proc.arpPat.tie[p] = 1 - proc.arpPat.tie[p].load(); grid->repaint(); });
            auto* back = button (*u, "BACK", [this, stepLen, grid] { proc.recGroupClose = true; proc.arpPat.recPos = (proc.arpPat.recPos.load() + stepLen() - 1) % stepLen(); grid->repaint(); });
            auto* chd = toggle (*u, "s_seqChord", "CHORD");                // v5 : CHORD = les notes jouees ensemble vont dans le meme pas ; 1 NOTE = une note par pas
            chd->setTooltip ("CHORD : notes played together (within 60 ms) are stored in the same step, up to 6 notes. 1 NOTE : one note per step.");
            auto* all = button (*u, "ALL RATCHET", [this, grid]
            { grid->pushUndo();   // v5 : remplace le potard RATCHET global : tous les pas passent au ratchet suivant (x1 > x2 > x3 > x4 > x1)
                int mx = 1; for (int k = 0; k < 16; ++k) mx = juce::jmax (mx, proc.arpPat.ratchet[k].load());
                const int nx = mx % 4 + 1;
                for (int k = 0; k < 16; ++k) proc.arpPat.ratchet[k] = nx;
                grid->repaint();
            });
            all->setTooltip ("Every step to the next ratchet value (x1, x2, x3, x4)");
            auto* t1 = tag (*u, "PATTERN LENGTH"); auto* t3 = tag (*u, "STEP RECORD  (SEQ)");
            refreshers.push_back ([=]
            {
                const bool seq = paramInt (proc.apvts, "s_arpType") == 1;
                for (juce::Component* c : { (juce::Component*) rec, (juce::Component*) rest, (juce::Component*) tie, (juce::Component*) back, (juce::Component*) chd }) dimmed (c, seq);
                const juce::String ct = paramInt (proc.apvts, "s_seqChord") != 0 ? "CHORD" : "1 NOTE";
                if (chd->getButtonText() != ct) chd->setButtonText (ct);
            });
            auto* rowR = button (*u, "RATCHET", nullptr); auto* rowS = button (*u, "STEP SPEED", nullptr);       // rangee du bas : ratchet ou vitesse du pas (meme principe que LANES 1-4 / 5-8)
            for (auto* b : { rowR, rowS }) { b->setClickingTogglesState (true); b->setRadioGroupId (4712); }
            rowR->setToggleState (true, juce::dontSendNotification);
            rowR->onClick = [grid] { grid->setSpeedRow (false); };
            rowS->onClick = [grid] { grid->setSpeedRow (true); };
            auto* t2 = tag (*u, "REC + play : notes played together = one chord step. Wheel = transpose.", juce::Justification::topLeft, 9.f);
            u->layoutFn = [=] (juce::Rectangle<int> r)
            {
                u->title = modern::on ? juce::String ("NOTE STEPS   (click : rest / note / accent)") : juce::String ("NOTE STEPS  (click : rest / note / accent  -  click numbers : select  -  ctrl+D : duplicate  -  ctrl+Z : undo)");
                t1->setBounds (r.getX(), r.getY(), 120, 10); len->setBounds (r.getX(), r.getY() + 12, 150, 28);
                rnd->setBounds (r.getX(), r.getY() + 46, 72, 22); clr->setBounds (r.getX() + 78, r.getY() + 46, 72, 22);
                t3->setBounds (r.getX() + 164, r.getY(), 150, 10);
                rec->setBounds (r.getX() + 164, r.getY() + 12, 74, 28); rest->setBounds (r.getX() + 244, r.getY() + 14, 70, 24);
                tie->setBounds (r.getX() + 164, r.getY() + 46, 74, 22); back->setBounds (r.getX() + 244, r.getY() + 46, 70, 22);
                chd->setBounds (r.getX() + 164, r.getY() + 74, 150, 26);
                t2->setVisible (! modern::on);                                    // v10 : texte d'aide retire en nouvelle interface
                t2->setBounds (r.getX(), r.getY() + 74, 156, 34);
                if (modern::on)                                                   // v10 : pas presque carres (hauteur des cases ~ largeur)
                {
                    const int gw = r.getWidth() - 330;
                    const float sw = ((float) gw - 3.f * 7.f) / 16.f;
                    grid->setBounds (r.getX() + 330, r.getY(), gw, juce::jmin (r.getHeight(), (int) (16.f + sw * 1.1f / 0.64f)));
                }
                else grid->setBounds (r.getX() + 330, r.getY(), r.getWidth() - 330, r.getHeight());
                rowR->setBounds (r.getRight() - 186, r.getY() - 25, 80, 18); rowS->setBounds (r.getRight() - 102, r.getY() - 25, 96, 18);
                all->setBounds (r.getRight() - 290, r.getY() - 25, 98, 18);
            };
        }
        // ---- rang 3 : pistes de modulation
        {
            auto* u = unit ("MODULATION LANES  (8 lanes, each drives any destination, with its own length)");
            struct L { juce::ComboBox *dst, *len; KnobUnit *amt, *glide; LaneEditor* ed; juce::TextButton *rnd, *clr; Tag* tg; juce::Component* card; };
            struct LaneCard : public juce::Component                         // v10 (nouvelle interface) : chaque piste dans son petit module en relief
            {
                LaneCard() { setInterceptsMouseClicks (false, false); }
                void paint (juce::Graphics& g) override
                {
                    const auto& th = look::T();
                    const auto b = getLocalBounds().toFloat().reduced (1.f);
                    g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (b.translated (0.f, 2.f), 7.f);
                    g.setGradientFill (juce::ColourGradient (juce::Colour (th.panelTop).brighter (0.35f), 0.f, b.getY(), juce::Colour (th.panelBot).brighter (0.12f), 0.f, b.getBottom(), false));
                    g.fillRoundedRectangle (b, 7.f);
                    g.setColour (juce::Colour (th.led).withAlpha (0.9f)); g.fillRoundedRectangle (b.getX(), b.getY() + 6.f, 3.f, b.getHeight() - 12.f, 1.5f);
                    g.setGradientFill (juce::ColourGradient (juce::Colour (th.capHi).withAlpha (0.7f), 0.f, b.getY(), juce::Colour (th.capLo).withAlpha (0.7f), 0.f, b.getBottom(), false));
                    g.drawRoundedRectangle (b, 7.f, 1.3f);
                }
            };
            auto lanes = std::make_shared<std::vector<L>>();
            auto page = std::make_shared<int>(0);                                 // 0 : pistes 1-4, 1 : pistes 5-8
            for (int i = 0; i < kLanes; ++i)
            {
                const juce::String q ("s_lane" + juce::String (i + 1));
                L l;
                { auto c = std::make_unique<LaneCard>(); l.card = c.get(); u->addChildComponent (*c); owned.push_back (std::move (c)); }   // ajoute avant le reste de la piste : dessous
                l.dst = dstCombo (*u, (q + "Dst").toRawUTF8()); l.len = combo (*u, (q + "Len").toRawUTF8());
                l.amt = knob (*u, (q + "Amt").toRawUTF8(), "AMOUNT", "-", "+"); l.glide = knob (*u, (q + "Glide").toRawUTF8(), "GLIDE");
                l.ed = new LaneEditor (proc, i); { std::unique_ptr<juce::Component> o (l.ed); u->addAndMakeVisible (*l.ed); owned.push_back (std::move (o)); }
                l.ed->grid = stepGrid;
                auto* ed = l.ed;
                l.rnd = button (*u, "RND", [ed] { if (ed->grid != nullptr) ed->grid->pushUndo(); ed->randomize(); }); l.clr = button (*u, "CLR", [ed] { if (ed->grid != nullptr) ed->grid->pushUndo(); ed->clear(); });
                l.tg = tag (*u, "LANE " + juce::String (i + 1), juce::Justification::centredLeft, 10.f);
                lanes->push_back (l);
            }
            auto* p1 = button (*u, "LANES 1-4", nullptr); auto* p2 = button (*u, "LANES 5-8", nullptr);
            for (auto* b : { p1, p2 }) { b->setClickingTogglesState (true); b->setRadioGroupId (4711); }
            p1->setToggleState (true, juce::dontSendNotification);
            auto relayout = [u] { u->resized(); u->repaint(); };
            p1->onClick = [page, relayout] { *page = 0; relayout(); };
            p2->onClick = [page, relayout] { *page = 1; relayout(); };
            // v10 (nouvelle interface) : seules les pistes utilisees (destination choisie) s'affichent ; + ADD LANE en ajoute une, la croix la retire
            auto added = std::make_shared<std::array<bool, kLanes>>(); added->fill (false);
            if (const char* fl = std::getenv ("FOUDRE_LANES")) for (int i = 0; i < juce::jlimit (0, kLanes, std::atoi (fl)); ++i) (*added)[(size_t) i] = true;   // banc d'essai (capture) ; jamais defini dans un DAW
            auto laneUsed = [this, added] (int i) { return (*added)[(size_t) i] || paramInt (proc.apvts, "s_lane" + juce::String (i + 1) + "Dst") > 0; };
            auto* addB = button (*u, "+  ADD LANE", nullptr);
            addB->onClick = [added, laneUsed, relayout] { for (int i = 0; i < kLanes; ++i) if (! laneUsed (i)) { (*added)[(size_t) i] = true; break; } relayout(); };
            auto xs = std::make_shared<std::vector<juce::TextButton*>>();
            for (int i = 0; i < kLanes; ++i)
                xs->push_back (button (*u, "X", [this, i, added, relayout]
                {
                    (*added)[(size_t) i] = false;
                    if (auto* q = proc.apvts.getParameter ("s_lane" + juce::String (i + 1) + "Dst")) q->setValueNotifyingHost (0.f);
                    relayout();
                }));
            {   // v10 : une destination a crans (STUT ENGAGE, DIV...) passe AMOUNT a 100 % : chaque case joue exactement son cran
                auto lastDst = std::make_shared<std::array<int, kLanes>>(); lastDst->fill (-1);
                refreshers.push_back ([this, lanes, lastDst]
                {
                    for (int i = 0; i < kLanes; ++i)
                    {
                        const int d = paramInt (proc.apvts, "s_lane" + juce::String (i + 1) + "Dst");
                        if ((*lastDst)[(size_t) i] >= 0 && d != (*lastDst)[(size_t) i] && (*lanes)[(size_t) i].ed->kind().type != 0)
                            if (auto* q = proc.apvts.getParameter ("s_lane" + juce::String (i + 1) + "Amt")) q->setValueNotifyingHost (q->convertTo0to1 (1.f));
                        if ((*lastDst)[(size_t) i] != d) { (*lastDst)[(size_t) i] = d; (*lanes)[(size_t) i].ed->repaint(); }
                    }
                });
            }
            {   // la liste suit les destinations choisies (menu, preset, projet)
                auto shownMask = std::make_shared<int> (-1);
                refreshers.push_back ([laneUsed, shownMask, u]
                {
                    if (! modern::on) return;
                    int m = 0; for (int i = 0; i < kLanes; ++i) if (laneUsed (i)) m |= 1 << i;
                    if (m != *shownMask) { *shownMask = m; u->resized(); u->repaint(); }
                });
            }
            u->layoutFn = [lanes, page, p1, p2, u, laneUsed, addB, xs] (juce::Rectangle<int> r)
            {
                p1->setVisible (! modern::on); p2->setVisible (! modern::on);
                addB->setVisible (modern::on);
                for (auto* xb : *xs) xb->setVisible (false);
                for (auto& l : *lanes) l.card->setVisible (false);
                u->title = modern::on ? juce::String ("MODULATION LANES  (each drives any destination, with its own length)") : u->title;
                if (modern::on)                                                   // v10 : pistes utilisees seulement, compactes : pas presque carres
                {
                    const int rh = 110;                                             // v10 : deux lignes par piste : reglages en haut, grandes cases en dessous
                    int row = 0;
                    for (int i = 0; i < kLanes; ++i)
                    {
                        auto& l = (*lanes)[(size_t) i];
                        const bool shown = laneUsed (i) && (row + 1) * rh <= r.getHeight() - 34;
                        for (juce::Component* c : { (juce::Component*) l.dst, (juce::Component*) l.len, (juce::Component*) l.amt, (juce::Component*) l.glide, (juce::Component*) l.ed, (juce::Component*) l.rnd, (juce::Component*) l.clr, (juce::Component*) l.tg })
                            c->setVisible (shown);
                        if (! shown) continue;
                        (*xs)[(size_t) i]->setVisible (true);
                        const int y0 = r.getY() + (row++) * rh;
                        l.card->setVisible (true); l.card->setBounds (r.getX(), y0 + 2, r.getWidth(), rh - 4);
                        const int x = r.getX() + 12, right = r.getRight() - 10;
                        const bool cont = l.ed->kind().type == 0;                          // reglage continu : AMOUNT / GLIDE ; a crans : la case dit tout
                        l.amt->setVisible (cont); l.glide->setVisible (cont);
                        l.tg->setBounds (x, y0 + 10, 56, 14);
                        l.dst->setBounds (x + 60, y0 + 7, 300, 24);
                        l.len->setBounds (x + 370, y0 + 8, 104, 22); l.rnd->setBounds (x + 480, y0 + 8, 62, 22); l.clr->setBounds (x + 548, y0 + 8, 62, 22);
                        (*xs)[(size_t) i]->setBounds (right - 30, y0 + 9, 26, 16);
                        const int ry = y0 + 34, rH = rh - 40;
                        l.amt->setBounds (x - 4, ry - 4, 62, rH + 6); l.glide->setBounds (x + 58, ry - 4, 62, rH + 6);
                        const int ex = x + 124;                                          // v10 : meme depart pour toutes les pistes (cases alignees, quel que soit le type)
                        l.ed->setBounds (ex, ry, right - ex, rH);
                    }
                    addB->setEnabled (row < kLanes);
                    addB->setBounds (r.getX(), r.getY() + row * rh + 8, 150, 26);
                    return;
                }
                const int rh = r.getHeight() / 4;
                p1->setBounds (r.getRight() - 170, r.getY() - 25, 80, 18); p2->setBounds (r.getRight() - 86, r.getY() - 25, 80, 18);
                for (int i = 0; i < kLanes; ++i)
                {
                    auto& l = (*lanes)[(size_t) i];
                    const bool shown = (i / 4) == *page;
                    for (juce::Component* c : { (juce::Component*) l.dst, (juce::Component*) l.len, (juce::Component*) l.amt, (juce::Component*) l.glide, (juce::Component*) l.ed, (juce::Component*) l.rnd, (juce::Component*) l.clr, (juce::Component*) l.tg })
                        c->setVisible (shown);
                    if (! shown) continue;
                    const int y = r.getY() + (i % 4) * rh;
                    l.tg->setBounds (r.getX(), y + 1, 60, 12);
                    l.dst->setBounds (r.getX(), y + 13, 150, 22); l.len->setBounds (r.getX(), y + 37, 150, 22);
                    l.rnd->setBounds (r.getX(), y + 61, 72, 18); l.clr->setBounds (r.getX() + 78, y + 61, 72, 18);
                    l.amt->setBounds (r.getX() + 160, y + 4, 80, rh - 8); l.glide->setBounds (r.getX() + 240, y + 4, 80, rh - 8);
                    l.ed->setBounds (r.getX() + 330, y + 3, r.getWidth() - 330, rh - 6);
                }
            };
        }
        {   // v10 : OFF / ARP / SEQ / LANES : la page montre seulement ce qui sert
            auto lastMode = std::make_shared<int> (-1);
            refreshers.push_back ([this, lastMode]
            {
                const int m = (paramInt (proc.apvts, "s_arpType") == 2 ? 3 : paramInt (proc.apvts, "s_arpType") == 1 ? 2 : (paramInt (proc.apvts, "s_arpOn") != 0 ? 1 : 0));
                if (m != *lastMode) { *lastMode = m; resized(); for (auto& u : units) { u->resized(); u->repaint(); } }
            });
        }
        startTimerHz (10);                                                // la page ARP rafraichit aussi ses reglages grises
        return;
    }

    // ================================================================ page SYNTH : flux du signal  (1) SOURCES  ->  (2) FILTRES  ->  (3) ENVELOPPES, puis bandeau FM / fold / macros / jeu / arp
    // ---- 1. sources (indices 0..2)
    {
        auto* u = unit ("VCO 1");
        auto* w = selector (*u, "s_wave1", waves); auto* o = selector (*u, "s_oct1", octs);
        auto* pw = knob (*u, "s_pw1", "PW");
        auto* vb = knob (*u, "s_vib", "LFO AMT"); auto* vw = knob (*u, "s_vibWheel", "+ WHEEL"); auto* va = knob (*u, "s_vibAT", "+ AFTER");
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            w->setBounds (r.getX(), r.getY() + 12, 148, 40); o->setBounds (r.getX(), r.getY() + 58, 148, 30);
            place (r, { pw, vb, vw, va }, 156, 64);
        };
    }
    {
        auto* u = unit ("VCO 2");
        auto* w = selector (*u, "s_wave2", waves); auto* o = selector (*u, "s_oct2", octs); auto* sy = toggle (*u, "s_sync", "HARD SYNC");
        auto* tu = knob (*u, "s_tune2", "PITCH", "-12", "+12"); auto* fi = knob (*u, "s_fine2", "FINE", "-", "+"); auto* pw = knob (*u, "s_pw2", "PW");
        auto* rg = knob (*u, "s_ring", "RING");
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            w->setBounds (r.getX(), r.getY() + 2, 148, 38); o->setBounds (r.getX(), r.getY() + 44, 148, 28); sy->setBounds (r.getX(), r.getY() + 76, 148, 28);
            place (r, { tu, fi, pw, rg }, 156, 64);
        };
    }
    {
        auto* u = unit ("MIXER  &  DRIFT");
        auto* a = knob (*u, "s_lvl1", "VCO 1"); auto* b = knob (*u, "s_lvl2", "VCO 2"); auto* sb = knob (*u, "s_sub", "SUB"); auto* c = knob (*u, "s_noise", "NOISE");
        auto* dr = knob (*u, "s_drift", "DRIFT"); auto* d = knob (*u, "s_master", "VOLUME");
        u->layoutFn = [=] (juce::Rectangle<int> r) { place (r, { a, b, sb, c, dr, d }, 0, juce::jmin (96, r.getWidth() / 6)); };
    }

    // ---- 2. filtres : l'element central (index 3)
    {
        auto* u = unit ("VC FILTER");
        auto* a = knob (*u, "s_lpf", "CUTOFF"); auto* b = knob (*u, "s_lpfRes", "RESONANCE"); auto* c = knob (*u, "s_fltEnv", "EG AMOUNT"); auto* e = knob (*u, "s_drive", "SATURATION");
        auto* d = knob (*u, "s_key", "KEY TRACK"); auto* lf = knob (*u, "s_fltLfo", "LFO 2"); auto* mo = knob (*u, "s_semMorph", "SV MORPH");
        auto* hc = knob (*u, "s_hpf", "HP CUTOFF"); auto* hr = knob (*u, "s_hpfRes", "HP PEAK");
        auto* ft = selector (*u, "s_ftype", juce::StringArray { "RAZOR", "LADDER CEM3320", "STATE VAR", "CASCADE" });
        auto fv = std::make_unique<FilterView> (proc.apvts); fv->syn = &proc.synth; fv->fastRefresh(); auto* fvp = fv.get(); u->addAndMakeVisible (*fv); owned.push_back (std::move (fv));
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            ft->setBounds (r.getX(), r.getY(), r.getWidth(), 32);
            fvp->setBounds (r.getX(), r.getY() + 38, r.getWidth(), 150);
            auto rest = r.withTrimmedTop (38 + 150 + 6);
            const int hh = juce::jmin (rest.getHeight() * 55 / 100, 150);
            const int cw = r.getWidth() / 4;
            place (rest.withHeight (hh), { a, b, c, e }, 0, cw);
            place (rest.withTrimmedTop (hh), { d, lf, mo, hc, hr }, 0, r.getWidth() / 5);
        };
    }

    // ---- 3. enveloppes et modulation (indices 4..6)
    {
        auto* u = unit ("ENVELOPE  -  FILTER");
        envFltUnit = u;
        auto* a = knob (*u, "s_fA", "ATTACK"); auto* d = knob (*u, "s_fD", "DECAY"); auto* s = knob (*u, "s_fS", "SUSTAIN"); auto* r2 = knob (*u, "s_fR", "RELEASE");
        auto ev = std::make_unique<EnvView> (proc.apvts, 'f'); auto* evp = ev.get(); u->addAndMakeVisible (*ev); owned.push_back (std::move (ev));
        u->layoutFn = [=] (juce::Rectangle<int> r) { evp->setBounds (r.getX(), r.getY() + 2, 124, r.getHeight() - 4); place (r, { a, d, s, r2 }, 130, 60); };
    }
    {
        // LINK : l'enveloppe FILTRE pilote aussi le volume ; ce panneau devient ENV 2, libre (matrice : source ENV AMP, ou raccourci DEST / AMOUNT)
        auto* u = unit ("ENVELOPE  -  AMP");
        auto* a = knob (*u, "s_aA", "ATTACK"); auto* d = knob (*u, "s_aD", "DECAY"); auto* s = knob (*u, "s_aS", "SUSTAIN"); auto* r2 = knob (*u, "s_aR", "RELEASE");
        auto ev = std::make_unique<EnvView> (proc.apvts, 'a'); auto* evp = ev.get(); u->addAndMakeVisible (*ev); owned.push_back (std::move (ev));
        auto* lk = toggle (*u, "s_envLink", "LINK");
        lk->setTooltip ("LINK: the filter envelope also drives the amp - this envelope becomes ENV 2, free for modulation");
        auto* dst = combo (*u, "s_env2Dst");
        auto* amt = knob (*u, "s_env2Amt", "AMOUNT", "-", "+");
        envLinkUnit = u; envLinkView = evp; envLinkDst = dst; envLinkAmt = amt;
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            const bool on = proc.apvts.getRawParameterValue ("s_envLink")->load() > 0.5f;
            lk->setVisible (on);                                              // v10 : plus de LINK (ENV 3 libre dans la matrice) ; le bouton ne reste que pour un ancien projet qui l'utilise, pour pouvoir le couper
            lk->setBounds (r.getX(), r.getY() + 2, 124, 22);
            evp->setVisible (! on); dst->setVisible (on); amt->setVisible (on);
            const auto side = juce::Rectangle<int> (r.getX(), r.getY() + 28, 124, r.getHeight() - 30);
            evp->setBounds (side);
            dst->setBounds (side.getX(), side.getY(), side.getWidth(), 22);
            amt->setBounds (side.withTrimmedTop (24));
            place (r, { a, d, s, r2 }, 130, 60);
        };
    }
    {
        auto* u = unit ("LFO  /  S&H");
        struct LfoSet { LfoView* view; SegmentSelector* wave; KnobUnit *rate, *slew, *fade; juce::ComboBox* sync; LedToggle* trig; };
        auto sets = std::make_shared<std::vector<LfoSet>>();
        for (int i = 1; i <= kLfos; ++i)
        {
            const juce::String pre ("s_l" + juce::String (i));
            LfoSet st;
            st.wave  = selector (*u, (pre + "Wave").toRawUTF8(), lfoWaves);
            st.rate  = knob (*u, (pre + "Rate").toRawUTF8(), "FREQUENCY");
            st.slew  = knob (*u, (pre + "Slew").toRawUTF8(), "S&H SLEW");
            st.fade  = knob (*u, (pre + "Fade").toRawUTF8(), "FADE-IN");
            st.sync  = combo (*u, (pre + "Sync").toRawUTF8());
            st.trig  = toggle (*u, (pre + "Trig").toRawUTF8(), "RETRIG");
            auto view = std::make_unique<LfoView> (proc.apvts, pre + "Wave", pre + "Slew", &proc.synth, i - 1);
            st.view = view.get(); u->addAndMakeVisible (*view); lfoViews.push_back (st.view); owned.push_back (std::move (view));
            sets->push_back (st);
        }
        auto pick = std::make_unique<juce::ComboBox>();
        for (int i = 1; i <= kLfos; ++i) pick->addItem ("LFO " + juce::String (i), i);
        pick->setSelectedId (1, juce::dontSendNotification);
        pick->setScrollWheelEnabled (false);
        u->addAndMakeVisible (*pick);
        auto* pk = pick.get(); owned.push_back (std::move (pick));
        auto show = [sets, pk]
        {
            const int sel = pk->getSelectedId() - 1;
            for (size_t k = 0; k < sets->size(); ++k)
            {
                auto& st = (*sets)[k]; const bool on = (int) k == sel;
                for (juce::Component* c : { (juce::Component*) st.view, (juce::Component*) st.wave, (juce::Component*) st.rate, (juce::Component*) st.slew,
                                            (juce::Component*) st.fade, (juce::Component*) st.sync, (juce::Component*) st.trig })
                    c->setVisible (on);
            }
        };
        pk->onChange = show; show();
        u->layoutFn = [sets, pk, show] (juce::Rectangle<int> r)
        {
            show();                                                    // ModuleUnit::resized() remet tout visible : on ne garde que le LFO choisi
            const int lw = 138, rx = r.getX() + lw + 8, rw = r.getWidth() - lw - 8;
            pk->setBounds (r.getX(), r.getY(), lw, 26);
            for (auto& st : *sets)
            {
                st.wave->setBounds (r.getX(), r.getY() + 32, lw, 40);
                st.sync->setBounds (r.getX(), r.getY() + 78, lw, 26);
                st.trig->setBounds (r.getX(), r.getY() + 108, lw, 30);
                st.view->setBounds (rx, r.getY(), rw, 42);
                const int cw = rw / 3, y = r.getY() + 46, h = r.getHeight() - 46;
                st.rate->setBounds (rx, y, cw, h); st.slew->setBounds (rx + cw, y, cw, h); st.fade->setBounds (rx + 2 * cw, y, cw, h);
            }
        };
    }

    // ---- bandeau du bas (indices 7..11) : macros, jeu, FM, ARP, POLY-MOD (v10 : le WAVEFOLDER est devenu un module du rack EFFECTS)
    {
        auto* u = unit ("MACROS");
        auto ks = std::make_shared<std::vector<KnobUnit*>>();
        for (int i = 1; i <= kMacros; ++i)
        {
            auto* k = knob (*u, ("s_m" + juce::String (i)).toRawUTF8(), "MACRO " + juce::String (i));
            k->slider.addMouseListener (this, false);
            ks->push_back (k); macroKnobs.push_back (k);
        }
        u->layoutFn = [ks] (juce::Rectangle<int> r)
        {
            const int cw = r.getWidth() / 4, kh = juce::jmin (r.getHeight() / 2, cw + 22);
            for (int i = 0; i < 8; ++i) (*ks)[(size_t) i]->setBounds (r.getX() + (i % 4) * cw, r.getY() + (i / 4) * kh, cw, kh);
        };
    }
    {
        auto* u = unit ("KEY ASSIGN");
        auto* as = selector (*u, "s_assign", juce::StringArray { "POLY", "MONO", "UNISON", "SHARE", "CHORD" });
        auto* hold = toggle (*u, "s_hold", "HOLD"); auto* learn = toggle (*u, "s_chordLearn", "LEARN CHORD");
        auto* det = knob (*u, "s_uniDetune", "DETUNE"); auto* gl = knob (*u, "s_glide", "PORTAMENTO");
        auto* bd = combo (*u, "s_bendRange");
        auto tg = std::make_unique<Tag> ("BEND RANGE", juce::Justification::centred); auto* tgp = tg.get(); u->addAndMakeVisible (*tg); owned.push_back (std::move (tg));
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            as->setBounds (r.getX(), r.getY(), r.getWidth(), 38);
            hold->setBounds (r.getX(), r.getY() + 44, r.getWidth() / 2 - 4, 30); learn->setBounds (r.getX() + r.getWidth() / 2, r.getY() + 44, r.getWidth() / 2, 30);
            const auto rest = r.withTrimmedTop (82);
            place (rest, { det, gl }, 0, 72);
            const int bx = r.getX() + 148, bw = r.getRight() - bx;
            tgp->setBounds (bx, rest.getCentreY() - 22, bw, 12); bd->setBounds (bx, rest.getCentreY() - 6, bw, 26);
        };
    }
    {
        auto* u = unit ("FM  (cross modulation)");
        // ---- page PRINCIPALE : caractere, quantite, rapport, enveloppe ; page AVANCEE : sens, modulateur, type, retour, profondeur selon la note...
        auto* depth = knob (*u, "s_fm", "AMOUNT");
        auto* ratio = knob (*u, "s_fmRatio", "RATIO");
        ratio->setChoices ({ "FREE", "1:2", "2:3", "1:1", "3:2", "2:1", "3:1", "4:1", "5:1", "7:1", "7:2", "x1.41", "5:2", "9:2", "6:1", "8:1", "x2.76", "x5.4" });
        auto* envAmt = knob (*u, "s_fmEnvAmt", "ENV AMT"); auto* dec = knob (*u, "s_fmDec", "DECAY");
        auto* vel = knob (*u, "s_fmVel", "VELOCITY"); auto* at = knob (*u, "s_fmAT", "AFTERTOUCH");
        auto* att = knob (*u, "s_fmAtt", "ATTACK"); auto* fine = knob (*u, "s_fmFine", "FINE", "-", "+");
        auto* fb = knob (*u, "s_fmFb", "FEEDBACK"); auto* key = knob (*u, "s_fmKey", "KEY SCALE");
        auto* dir = selector (*u, "s_fmDir", juce::StringArray { "2>1", "1>2", "BOTH" });
        auto* wave = selector (*u, "s_fmWave", juce::StringArray { "OSC", "SIN", "TRI", "SQR" });
        auto* type = selector (*u, "s_fmType", juce::StringArray { "EXP", "LINEAR" });
        auto tag = [this, u] (const juce::String& t) { auto c = std::make_unique<Tag> (t); auto* r = c.get(); u->addAndMakeVisible (*r); owned.push_back (std::move (c)); return r; };
        auto* tPal = tag ("CHARACTER"); auto* tDir = tag ("DIRECTION"); auto* tWav = tag ("MODULATOR"); auto* tTyp = tag ("FM TYPE");
        // caracteres : un clic regle tout (ondes, ratio, profondeur, enveloppes d'amplitude) ; tout reste ensuite ajustable
        struct Ch { const char* name; float fm; int ratio, mwave, dir; float envAmt, att, dec, fine, vel, at; int type; float fb, key; int w1, w2; float lvl2, aA, aD, aS, aR; };
        static const Ch kCh[] {
            { "BELL",     0.30f, 10, 1, 0, 0.60f, 0.00f, 0.70f, 0.f, 0.30f, 0.00f, 1, 0.00f, 0.5f, 3, 3, 0.f, 0.000f, 0.75f, 0.00f, 0.60f },
            { "E-PIANO",  0.22f,  3, 1, 0, 0.50f, 0.00f, 0.40f, 0.f, 0.60f, 0.00f, 1, 0.00f, 0.6f, 3, 3, 0.f, 0.000f, 0.60f, 0.15f, 0.35f },
            { "TINE",     0.20f,  3, 1, 0, 0.75f, 0.00f, 0.22f, 0.f, 0.80f, 0.00f, 1, 0.10f, 0.5f, 3, 3, 0.f, 0.000f, 0.50f, 0.10f, 0.30f },
            { "MARIMBA",  0.22f,  7, 1, 0, 0.65f, 0.00f, 0.18f, 0.f, 0.50f, 0.00f, 1, 0.00f, 0.4f, 3, 3, 0.f, 0.000f, 0.35f, 0.00f, 0.25f },
            { "GLASS",    0.16f,  8, 1, 0, 0.45f, 0.00f, 0.60f, 0.f, 0.40f, 0.20f, 1, 0.00f, 0.5f, 3, 3, 0.f, 0.000f, 0.80f, 0.00f, 0.60f },
            { "BRASS",    0.25f,  3, 1, 0, 0.50f, 0.35f, 0.50f, 0.f, 0.40f, 0.40f, 1, 0.00f, 0.3f, 3, 3, 0.f, 0.080f, 0.40f, 0.80f, 0.20f },
            { "ORGAN",    0.28f,  5, 1, 0, 0.00f, 0.00f, 0.50f, 0.f, 0.00f, 0.00f, 1, 0.15f, 0.0f, 3, 3, 0.f, 0.010f, 0.30f, 1.00f, 0.12f },
            { "GONG",     0.35f, 16, 1, 0, 0.50f, 0.00f, 0.80f, 0.f, 0.20f, 0.00f, 1, 0.10f, 0.3f, 3, 3, 0.f, 0.000f, 0.90f, 0.00f, 0.75f },
            { "WOOD",     0.30f, 12, 1, 0, 0.85f, 0.00f, 0.12f, 0.f, 0.60f, 0.00f, 1, 0.00f, 0.3f, 3, 3, 0.f, 0.000f, 0.20f, 0.00f, 0.14f },
            { "STRING",   0.22f,  3, 1, 0, 0.60f, 0.00f, 0.30f, 0.f, 0.50f, 0.00f, 1, 0.30f, 0.4f, 3, 3, 0.f, 0.000f, 0.55f, 0.10f, 0.30f },
            { "FM BASS",  0.30f,  1, 1, 0, 0.50f, 0.00f, 0.22f, 0.f, 0.60f, 0.00f, 1, 0.25f, 0.2f, 3, 3, 0.f, 0.000f, 0.50f, 0.60f, 0.15f },
            { "CLAV",     0.25f,  6, 1, 0, 0.70f, 0.00f, 0.10f, 0.f, 0.70f, 0.00f, 1, 0.10f, 0.3f, 3, 3, 0.f, 0.000f, 0.22f, 0.00f, 0.12f },
            { "CHOIR",    0.12f,  4, 1, 0, 0.20f, 0.50f, 0.70f, 0.f, 0.00f, 0.50f, 1, 0.00f, 0.2f, 3, 3, 0.f, 0.550f, 0.50f, 0.90f, 0.70f },
            { "SPACE",    0.20f, 17, 1, 0, 0.30f, 0.60f, 0.90f, 0.f, 0.00f, 0.40f, 1, 0.10f, 0.2f, 3, 3, 0.f, 0.650f, 0.60f, 0.90f, 0.80f },
            { "LASER",    0.55f,  9, 1, 0, 1.00f, 0.00f, 0.12f, 0.f, 0.30f, 0.00f, 0, 0.00f, 0.0f, 3, 3, 0.f, 0.000f, 0.30f, 0.00f, 0.20f },
            { "METAL",    0.45f, 11, 2, 2, 0.30f, 0.00f, 0.60f, 0.15f, 0.00f, 0.00f, 0, 0.00f, 0.0f, 2, 2, 0.3f, 0.000f, 0.60f, 0.00f, 0.40f },
            { "GROWL",    0.55f,  1, 3, 0, 0.00f, 0.00f, 0.40f, 0.20f, 0.00f, 0.30f, 0, 0.00f, 0.0f, 0, 0, 0.2f, 0.010f, 0.40f, 0.90f, 0.15f } };
        constexpr int kNCh = (int) (sizeof (kCh) / sizeof (kCh[0]));
        auto pal = std::make_unique<juce::ComboBox>();
        pal->addItem ("choose...", 1); for (int i = 0; i < kNCh; ++i) pal->addItem (kCh[i].name, i + 2);
        pal->setSelectedId (1, juce::dontSendNotification); pal->setScrollWheelEnabled (false);
        u->addAndMakeVisible (*pal);
        auto* palP = pal.get(); owned.push_back (std::move (pal));
        palP->onChange = [this, palP]
        {
            const int id = palP->getSelectedId();
            if (id < 2) return;
            const auto& c = kCh[id - 2];
            auto S = [this] (const char* n, float v) { proc.setParamReal (n, v); };
            S ("s_oct2", 2.f); S ("s_tune2", 0.f); S ("s_fine2", 0.f);                     // le rapport du caractere s'entend tel quel
            S ("s_fm", c.fm); S ("s_fmRatio", (float) c.ratio); S ("s_fmWave", (float) c.mwave); S ("s_fmDir", (float) c.dir);
            S ("s_fmEnvAmt", c.envAmt); S ("s_fmAtt", c.att); S ("s_fmDec", c.dec); S ("s_fmFine", c.fine); S ("s_fmVel", c.vel); S ("s_fmAT", c.at);
            S ("s_fmType", (float) c.type); S ("s_fmFb", c.fb); S ("s_fmKey", c.key);
            S ("s_wave1", (float) c.w1); S ("s_wave2", (float) c.w2); S ("s_lvl1", 0.8f); S ("s_lvl2", c.lvl2);          // le modulateur reste muet : on n'entend que la porteuse
            S ("s_aA", c.aA); S ("s_aD", c.aD); S ("s_aS", c.aS); S ("s_aR", c.aR); S ("s_lpf", 0.9f); S ("s_fltEnv", 0.f);
        };
        // de : tire un son FM musical (rapports harmoniques ou cloche, decay coherent, modulation de phase)
        auto dice = std::make_unique<juce::TextButton> ("DICE");
        u->addAndMakeVisible (*dice); auto* diceP = dice.get(); owned.push_back (std::move (dice));
        diceP->setTooltip ("Random musical FM sound");
        diceP->onClick = [this]
        {
            static juce::Random rnd;
            static const int harmonic[] { 3, 3, 5, 5, 6, 7, 4, 1, 10, 12, 8, 16 };           // surtout 1:1, 2:1, 3:1, 4:1, 3:2, 1:2, cloches
            const int ratioIdx = harmonic[rnd.nextInt ((int) (sizeof (harmonic) / sizeof (harmonic[0])))];
            const float dec = 0.1f + rnd.nextFloat() * 0.7f, sustained = rnd.nextFloat() < 0.25f ? 1.f : 0.f;
            auto S = [this] (const char* n, float v) { proc.setParamReal (n, v); };
            S ("s_oct2", 2.f); S ("s_tune2", 0.f); S ("s_fine2", 0.f);
            S ("s_fmType", 1.f); S ("s_fmDir", 0.f); S ("s_fmWave", 1.f); S ("s_fmRatio", (float) ratioIdx);
            S ("s_fm", 0.12f + rnd.nextFloat() * 0.3f); S ("s_fmEnvAmt", sustained > 0.f ? rnd.nextFloat() * 0.3f : 0.3f + rnd.nextFloat() * 0.6f);
            S ("s_fmDec", dec); S ("s_fmAtt", sustained > 0.f ? rnd.nextFloat() * 0.5f : 0.f); S ("s_fmFb", rnd.nextFloat() < 0.4f ? rnd.nextFloat() * 0.35f : 0.f);
            S ("s_fmKey", 0.3f + rnd.nextFloat() * 0.4f); S ("s_fmVel", 0.2f + rnd.nextFloat() * 0.5f); S ("s_fmFine", 0.f); S ("s_fmAT", rnd.nextFloat() < 0.5f ? 0.3f : 0.f);
            S ("s_wave1", 3.f); S ("s_wave2", 3.f); S ("s_lvl1", 0.8f); S ("s_lvl2", 0.f); S ("s_lpf", 0.9f); S ("s_fltEnv", 0.f);
            S ("s_aA", sustained > 0.f ? rnd.nextFloat() * 0.5f : 0.f); S ("s_aD", juce::jmin (0.95f, dec + 0.1f)); S ("s_aS", sustained > 0.f ? 0.8f : rnd.nextFloat() * 0.2f); S ("s_aR", 0.2f + rnd.nextFloat() * 0.5f);
        };
        auto more = std::make_unique<juce::TextButton> ("MORE");
        more->setClickingTogglesState (true); u->addAndMakeVisible (*more); auto* moreP = more.get(); owned.push_back (std::move (more));
        moreP->setTooltip ("Advanced FM controls");
        moreP->onClick = [u, moreP] { moreP->setButtonText (moreP->getToggleState() ? "BACK" : "MORE"); u->resized(); };
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            const bool adv = moreP->getToggleState();
            const int dw = juce::jmin (110, r.getWidth() / 3), x = r.getX() + dw + 6, w = r.getWidth() - dw - 6;
            for (auto* c : std::vector<juce::Component*> { tPal, palP, diceP, ratio, envAmt, dec, att, vel, at })                           // page principale
                c->setVisible (! adv);
            for (auto* c : std::vector<juce::Component*> { tDir, dir, tWav, wave, tTyp, type, fine, fb, key })                              // page avancee
                c->setVisible (adv);
            depth->setVisible (true); moreP->setVisible (true);
            depth->setBounds (r.getX(), r.getY() + 20, dw, r.getHeight() - 20);
            const int ky = r.getY() + 46, kh = (r.getHeight() - 46) / 2, cw = w / 3;
            if (! adv)
            {
                tPal->setBounds (x, r.getY(), 90, 10);
                palP->setBounds (x, r.getY() + 12, w / 2, 28); diceP->setBounds (x + w / 2 + 4, r.getY() + 12, w / 4 - 4, 28); moreP->setBounds (x + w * 3 / 4 + 4, r.getY() + 12, w / 4 - 4, 28);
                int i = 0; for (auto* k : { ratio, envAmt, dec, att, vel, at }) { k->setBounds (x + (i % 3) * cw, ky + (i / 3) * kh, cw, kh); ++i; }
            }
            else
            {
                tDir->setBounds (x, r.getY(), 90, 10); dir->setBounds (x, r.getY() + 12, w / 3 - 4, 30);
                tWav->setBounds (x + w / 3, r.getY(), 90, 10); wave->setBounds (x + w / 3, r.getY() + 12, w / 3 - 4, 30);
                tTyp->setBounds (x + 2 * w / 3, r.getY(), 90, 10); type->setBounds (x + 2 * w / 3, r.getY() + 12, w / 3, 30);
                moreP->setBounds (r.getX() + 2, r.getY() - 2, dw - 4, 20);
                int i = 0; for (auto* k : { fb, key, fine }) { k->setBounds (x + i * cw, ky, cw, kh); ++i; }
            }
        };
    }
    {
        auto* u = unit ("ARP");
        auto* on = modeSel (*u);
        auto* rt = knob (*u, "s_arpRate", "RATE"); auto* gt = knob (*u, "s_arpGate", "GATE");
        auto tg = std::make_unique<Tag> ("full control : ARP tab", juce::Justification::centred, 8.5f); auto* tgp = tg.get(); u->addAndMakeVisible (*tg); owned.push_back (std::move (tg));
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            on->setBounds (r.getX(), r.getY(), r.getWidth(), 38);
            place (r.withTrimmedTop (46).withTrimmedBottom (14), { rt, gt }, 0, r.getWidth() / 2);
            tgp->setVisible (! modern::on);                                       // v10 : texte d'aide retire en nouvelle interface
            tgp->setBounds (r.getX(), r.getBottom() - 12, r.getWidth(), 12);
        };
    }
    {   // index 12 : poly-mod facon Prophet-5 (enveloppe de filtre et VCO 2 -> frequence / largeur du VCO 1, filtre)
        auto* u = unit ("POLY-MOD");
        auto* a = knob (*u, "s_pmEnv", "FILTER ENV"); auto* b = knob (*u, "s_pmOsc", "OSC 2");
        auto* t1 = toggle (*u, "s_pmFreq", "FREQ A"); auto* t2 = toggle (*u, "s_pmPw", "PW A"); auto* t3 = toggle (*u, "s_pmFilt", "VCF");
        u->layoutFn = [=] (juce::Rectangle<int> r)
        {
            const int th = 30, tw = (r.getWidth() - 8) / 3;
            int x = r.getX(); for (auto* t : { t1, t2, t3 }) { t->setBounds (x, r.getY(), tw, th); x += tw + 4; }
            place (r.withTrimmedTop (th + 8), { a, b }, 0, r.getWidth() / 2);
        };
    }
    startTimerHz (10);
}

void SynthPanel::timerCallback()
{
    for (auto* v : lfoViews) v->repaint();
    for (auto& f : refreshers) f();
    if (envLinkUnit != nullptr)                                                         // LINK : titre et commandes du panneau AMP / ENV 2
    {
        const bool on = proc.apvts.getRawParameterValue ("s_envLink")->load() > 0.5f;
        const juce::String t = on ? "ENV 2  -  FREE  (AMP = FILTER ENV)" : "ENVELOPE  -  AMP";
        if (envLinkUnit->title != t || envLinkDst->isVisible() != on) { envLinkUnit->title = t; envLinkUnit->resized(); envLinkUnit->repaint(); }
        if (envFltUnit != nullptr) { const juce::String tf = on ? "ENVELOPE  -  FILTER  +  AMP" : "ENVELOPE  -  FILTER"; if (envFltUnit->title != tf) { envFltUnit->title = tf; envFltUnit->repaint(); } }
    }
    // le nom de chaque macro = destination de la premiere ligne de matrice qu'elle pilote
    for (size_t k = 0; k < macroKnobs.size(); ++k)
    {
        juce::String name = "MACRO " + juce::String ((int) k + 1);
        if (proc.isLearning ("s_m" + juce::String ((int) k + 1))) name = "LEARN CC...";
        else if (proc.macroName ((int) k).isNotEmpty()) name = proc.macroName ((int) k);          // v10 : nom donne par l'utilisateur (clic droit > Renommer)
        else
            for (int sl = 1; sl <= kSlots; ++sl)
            {
                auto* sp = proc.apvts.getRawParameterValue ("s_slot" + juce::String (sl) + "Src");
                auto* dp = proc.apvts.getRawParameterValue ("s_slot" + juce::String (sl) + "Dst");
                if (sp != nullptr && dp != nullptr && (int) sp->load() == macroSrc ((int) k) && (int) dp->load() > 0) {
                    name = juce::String (kModDstNames[(int) dp->load()]);                // etiquette courte : "ENSEMBLE MIX" -> "ENSEMBLE"
                    if (name.length() > 9 && (name.endsWith (" MIX") || name.endsWith (" AMT"))) name = name.dropLastCharacters (4);
                    if (name.length() > 9) name = name.replace ("DECAY", "DCY").replace ("CUTOFF", "CUT").replace ("SHIMMER", "SHIMR");
                    break; }
            }
        if (macroKnobs[k]->text != name) { macroKnobs[k]->text = name; macroKnobs[k]->repaint(); }
    }
}

void SynthPanel::mouseDown (const juce::MouseEvent&) {}          // le menu MIDI (clic droit) est porte par chaque potard

void SynthPanel::paint (juce::Graphics& g) { g.drawImageAt (tex, 0, 0); }
void SynthPanel::rebuild() { paintFacade (tex, getWidth(), getHeight(), false); repaint(); for (auto& u : units) u->repaint(); }

void SynthPanel::resized()
{
    const int W = getWidth(), gap = 8;
    auto row = [&] (int y, int h, std::initializer_list<std::pair<size_t, float>> items)
    {
        float total = 0.f; for (auto& it : items) total += it.second;
        const int usable = W - 20 - gap * ((int) items.size() - 1);
        int x = 10;
        for (auto& it : items)
        {
            const int w = juce::roundToInt ((float) usable * it.second / total);
            units[it.first]->fullHeight = h;
            units[it.first]->setBounds (x, y, w, h);
            x += w + gap;
        }
    };
    if (page == 1 && modern::on)                                          // v10 : colonne etroite (300 px), modules a la hauteur de leur contenu ; grille et pistes a droite (LANES : les pistes prennent toute la hauteur)
    {
        const int md = (paramInt (proc.apvts, "s_arpType") == 2 ? 3 : paramInt (proc.apvts, "s_arpType") == 1 ? 2 : (paramInt (proc.apvts, "s_arpOn") != 0 ? 1 : 0));
        const int lw = 300, rx = 10 + lw + gap, rw = W - 10 - rx, clockH = 160;
        const int arpH = 38 + 74 + (md == 1 ? 184 + 128 : 0) + (md != 0 ? 62 + 42 : 0);
        units[0]->fullHeight = arpH; units[0]->setBounds (10, 0, lw, arpH);
        units[1]->fullHeight = clockH; units[1]->setBounds (10, arpH + gap, lw, clockH);
        units[2]->setVisible (md != 3);
        const int ly = md == 3 ? 0 : 158;
        units[2]->fullHeight = 150; units[2]->setBounds (rx, 0, rw, 150);
        units[3]->fullHeight = getHeight() - ly; units[3]->setBounds (rx, ly, rw, getHeight() - ly);
        paintFacade (tex, W, getHeight(), false);
        return;
    }
    if (page == 1)
    {
        row (0, 200, { { 0, 520.f }, { 1, 880.f } });
        row (208, 130, { { 2, 1.f } });
        row (346, 386, { { 3, 1.f } });
        paintFacade (tex, W, getHeight(), false);
        return;
    }
    {   // colonnes : sources | filtres | enveloppes ; puis le bandeau du bas
        const int cx = 10, srcW = 420, envW = 392, fltW = W - 20 - srcW - envW - 2 * gap;
        for (int k = 0; k < 3; ++k) { units[(size_t) k]->fullHeight = 160; units[(size_t) k]->setBounds (cx, k * (160 + gap), srcW, 160); }
        units[3]->fullHeight = 496; units[3]->setBounds (cx + srcW + gap, 0, fltW, 496);
        const int eh[3] { 146, 146, 188 }; int y = 0;
        for (int k = 0; k < 3; ++k) { units[(size_t) (4 + k)]->fullHeight = eh[k]; units[(size_t) (4 + k)]->setBounds (W - 10 - envW, y, envW, eh[k]); y += eh[k] + gap; }
        row (504, 224, { { 9, 450.f }, { 11, 230.f }, { 7, 330.f }, { 8, 290.f }, { 10, 210.f } });
    }
    paintFacade (tex, W, getHeight(), false);
}

MatrixDrawer::MatrixDrawer (juce::AudioProcessorValueTreeState& apvts)
{
    for (int i = 1; i <= kSlots; ++i)
    {
        const juce::String pre ("s_slot" + juce::String (i));
        auto r = std::make_unique<Row>();
        for (auto* cb : { &r->src, &r->dst, &r->dir }) cb->setScrollWheelEnabled (false);
        r->dir.addItemList ({ "FORWARD", "BACKWARD", "BOTH" }, 1);                       // sens : l'anneau du potard suit ce choix
        fillGrouped (r->src, srcFamilies(), kModSrcNames);
        fillGrouped (r->dst, dstFamilies(), kModDstNames);
        r->amt.detent = 0.0; r->amt.showMark = true;
        r->amt.setPopupDisplayEnabled (true, true, nullptr);
        r->amt.setScrollWheelEnabled (false);
        r->amt.setDoubleClickReturnValue (true, 0.0);
        addAndMakeVisible (r->src); addAndMakeVisible (r->dst); addAndMakeVisible (r->dir); addAndMakeVisible (r->amt);
        comboAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, pre + "Dir", r->dir));
        idAtt.push_back (std::make_shared<IdComboAttachment> (apvts, pre + "Src", r->src));
        idAtt.push_back (std::make_shared<IdComboAttachment> (apvts, pre + "Dst", r->dst));
        sliderAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, pre + "Amt", r->amt));
        rows.push_back (std::move (r));
    }
}

void MatrixDrawer::paint (juce::Graphics& g)
{
    const auto& th = look::T();
    const auto b = getLocalBounds().toFloat();
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (b.translated (0.f, 3.f), 7.f);
    g.setGradientFill (juce::ColourGradient (juce::Colour (th.plateTop), 0.f, 0.f, juce::Colour (th.plateBot), 0.f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 7.f);
    g.setColour (juce::Colour (th.accent).withAlpha (0.7f));
    g.drawRoundedRectangle (b.reduced (1.f), 7.f, 1.3f);
    g.setColour (look::print.withAlpha (0.95f));
    g.setFont (bold (13.f));
    g.drawText ("MODULATION MATRIX   (reaches the filters, the FX rack, delay and reverb)", 14, 6, getWidth() - 28, 18, juce::Justification::centredLeft, false);
    g.setColour (juce::Colour (th.accent).withAlpha (0.45f));
    g.fillRect (14, 28, getWidth() - 28, 1);
    g.setColour (look::print.withAlpha (0.6f));
    g.setFont (bold (9.f));
    g.drawText ("SOURCE", 14, 30, 150, 8, juce::Justification::centredLeft, false);
    g.drawText ("DESTINATION", 172, 30, 176, 8, juce::Justification::centredLeft, false);
    g.drawText ("DIRECTION", 358, 30, 100, 8, juce::Justification::centredLeft, false);
    g.drawText ("AMOUNT", 468, 30, 100, 8, juce::Justification::centredLeft, false);
}

void MatrixDrawer::resized()
{
    const int rowH = 32;
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const int y = 42 + (int) i * rowH;
        rows[i]->src.setBounds (14, y, 150, 26);
        rows[i]->dst.setBounds (172, y, 176, 26);
        rows[i]->dir.setBounds (358, y, 100, 26);
        rows[i]->amt.setBounds (468, y, getWidth() - 468 - 16, 26);
    }
}

// ================================================================ v10 : onglet MATRIX (nouvelle interface) : memes plaques que la page SYNTH
namespace
{
// familles de sources : les couleurs des cables de l'ancienne patchbay
juce::Colour srcColour (int s)
{
    if (s >= MsLfo1 && s <= MsLfo4) return juce::Colour (0xff3aa0d8);
    if ((s >= MsMac1 && s <= MsMac4) || (s >= MsMac5 && s <= MsMac8)) return juce::Colour (0xffe3b23a);
    if (s == MsEnv || s == MsAmpEnv || s == MsEnv3) return juce::Colour (0xff53b86a);
    if (s == MsRandom) return juce::Colour (0xffe6e4da);
    if (s >= MsArp1 && s <= MsArp8) return juce::Colour (0xffc05ad8);
    if (s > 0) return juce::Colour (0xffd8482a);
    return look::print.withAlpha (0.45f);
}
int chipOfDst (int d)                                                   // filtres : 1 OSC, 2 FILTER, 3 FX, 4 ARP, 5 autres (ENV, LFO, OUTPUT)
{
    static std::vector<int> m;
    if (m.empty())
    {
        m.assign ((size_t) kNumModDst, 5);
        std::function<void (const Fam&, int)> walk = [&] (const Fam& f, int c) { for (int i : f.items) m[(size_t) i] = c; for (const auto& s : f.subs) walk (s, c); };
        for (const auto& f : dstFamilies())
        {
            const juce::String t (f.title);
            walk (f, (t.startsWith ("OSC") || t.startsWith ("FM")) ? 1 : t == "FILTER" ? 2 : t.startsWith ("FX") ? 3 : t.startsWith ("ARP") ? 4 : 5);
        }
    }
    return d > 0 && d < (int) m.size() ? m[(size_t) d] : 5;
}
float rawOf (juce::AudioProcessorValueTreeState& a, const juce::String& id) { if (auto* p = a.getRawParameterValue (id)) return p->load(); return 0.f; }
void setReal (juce::AudioProcessorValueTreeState& a, const juce::String& id, float v) { if (auto* p = a.getParameter (id)) p->setValueNotifyingHost (p->convertTo0to1 (v)); }
juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }
juce::String slotId (int s, const char* what) { return "s_slot" + juce::String (s) + what; }
juce::Font plain (float h) { return juce::Font (juce::FontOptions (h)); }
juce::Colour ink() { return look::print; }
juce::Colour inkDim() { return look::print.withAlpha (0.55f); }
juce::Colour trimC() { return juce::Colour (look::T().accent); }

// apercu d'une source : les LFO en direct (meme horloge que le moteur), les autres en icone
void drawSrcCurve (juce::Graphics& g, juce::Rectangle<float> r, int s, const zephyr::Synth& syn, juce::AudioProcessorValueTreeState& a, juce::Colour col, float thick)
{
    juce::Path p;
    const int n = juce::jmax (8, (int) r.getWidth());
    auto add = [&] (int k, float v) { const float x = r.getX() + r.getWidth() * (float) k / (float) n, y = r.getCentreY() - juce::jlimit (-1.f, 1.f, v) * r.getHeight() * 0.42f; if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); };
    if (s >= MsLfo1 && s <= MsLfo4)
    {
        const int i = s - MsLfo1;
        const int w = juce::roundToInt (rawOf (a, "s_l" + juce::String (i + 1) + "Wave"));
        const float now = syn.shownLive[i].load (std::memory_order_relaxed) ? syn.shownPh[i].load (std::memory_order_relaxed) : 1.f;
        for (int k = 0; k <= n; ++k)
        {
            const float c = now - 2.f + 2.f * (float) k / (float) n, ph = c - std::floor (c);
            add (k, w == 4 ? std::sin (std::floor (c) * 12.9898f + 3.f) * 0.8f : zephyr::Synth::lfoWave (juce::jmin (ph, 0.9999f), w, 0.f));
        }
    }
    else
        for (int k = 0; k <= n; ++k)
        {
            const float u = (float) k / (float) n;
            float v = 0.f;
            if (s == MsEnv || s == MsAmpEnv || s == MsEnv3) v = u < 0.12f ? -0.8f + 1.6f * u / 0.12f : (u < 0.4f ? 0.8f - 0.9f * (u - 0.12f) / 0.28f : (u < 0.8f ? -0.1f : -0.1f - 0.7f * (u - 0.8f) / 0.2f));
            else if (s == MsVel || s == MsKey) v = -0.8f + 1.6f * std::pow (u, 0.6f);
            else if (s == MsChanAT || s == MsPolyAT) v = -0.8f + 1.6f * u * u;
            else if (s == MsWheel) v = -0.8f + 1.6f * u;
            else if (s == MsRandom) v = std::sin (std::floor (u * 6.f) * 7.3f) * 0.8f;
            else if (s >= MsArp1 && s <= MsArp8) v = std::sin (std::floor (u * 8.f) * 2.1f + 0.4f) * 0.7f;
            else if (s > 0) v = 0.25f;                                                       // macros : une position fixe
            add (k, v);
        }
    g.setColour (col.withAlpha (0.25f)); g.strokePath (p, juce::PathStrokeType (thick * 2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (col.brighter (0.25f)); g.strokePath (p, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// quantite d'une route : barre partant du centre (a droite = avant, a gauche = arriere, des deux cotes = BOTH) ; cran au zero, double-clic = 0
struct AmtBar : public juce::Component
{
    AmtBar (juce::AudioProcessorValueTreeState& a, const juce::String& p)
        : apvts (a), pre (p),
          amt (*a.getParameter (p + "Amt"), [this] (float) { repaint(); }), dir (*a.getParameter (p + "Dir"), [this] (float) { repaint(); })
    { amt.sendInitialUpdate(); dir.sendInitialUpdate(); setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); }
    float amtV() const { return rawOf (apvts, pre + "Amt"); }
    int dirV() const { return juce::roundToInt (rawOf (apvts, pre + "Dir")); }
    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat();
        const float cx = r.getCentreX(), cy = r.getCentreY(), half = (r.getWidth() - 8.f) * 0.5f;
        g.setColour (juce::Colours::black.withAlpha (0.7f)); g.fillRoundedRectangle (r.getX() + 4.f, cy - 4.f, r.getWidth() - 8.f, 8.f, 3.f);
        g.setColour (trimC().withAlpha (0.35f)); g.drawRoundedRectangle (r.getX() + 4.f, cy - 4.f, r.getWidth() - 8.f, 8.f, 3.f, 0.8f);
        const float v = amtV(); const int d = dirV();
        if (v > 0.0005f)
        {
            g.setColour (col.withAlpha (d == 2 ? 0.8f : 1.f));
            if (d != 1) g.fillRoundedRectangle (cx, cy - 3.f, v * half, 6.f, 2.5f);
            if (d != 0) g.fillRoundedRectangle (cx - v * half, cy - 3.f, v * half, 6.f, 2.5f);
        }
        g.setColour (look::cvRing); g.fillRect (cx - 1.f, cy - 8.f, 2.f, 16.f);              // repere orange du cran, comme sur les potards
    }
    void mouseDown (const juce::MouseEvent& e) override { amt.beginGesture(); dir.beginGesture(); apply (e); }
    void mouseDrag (const juce::MouseEvent& e) override { apply (e); }
    void mouseUp (const juce::MouseEvent&) override { amt.endGesture(); dir.endGesture(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { amt.setValueAsCompleteGesture (0.f); }
    void apply (const juce::MouseEvent& e)
    {
        const float half = ((float) getWidth() - 8.f) * 0.5f;
        float u = juce::jlimit (-1.f, 1.f, (e.position.x - (float) getWidth() * 0.5f) / half);
        if (std::abs (u) < 0.03f) u = 0.f;                                                 // cran magnetique au zero
        if (dirV() != 2 && u != 0.f) dir.setValueAsPartOfGesture (u < 0.f ? 1.f : 0.f);
        amt.setValueAsPartOfGesture (std::abs (u));
    }
    juce::AudioProcessorValueTreeState& apvts; juce::String pre;
    juce::ParameterAttachment amt, dir;
    juce::Colour col = look::cvRing;
};

// geometrie commune d'une ligne de route (les en-tetes de colonnes s'y alignent)
struct RowGeo { juce::Rectangle<int> num, src, bar, value, dst, dir, live, cross; };
RowGeo rowGeo (int w, int h)
{
    RowGeo g;
    g.num = { 4, 0, 30, h };
    g.src = { 40, 5, 186, h - 10 };
    g.cross = { w - 32, 0, 28, h };
    g.live = { g.cross.getX() - 8 - 120, 5, 120, h - 10 };
    g.dir = { g.live.getX() - 14 - 124, 5, 124, h - 10 };
    g.dst = { g.dir.getX() - 10 - 214, 5, 214, h - 10 };
    g.value = { g.dst.getX() - 12 - 66, 0, 66, h };
    g.bar = { g.src.getRight() + 16, 4, g.value.getX() - 10 - (g.src.getRight() + 16), h - 8 };
    return g;
}
constexpr int kRowH = 42;
}

struct MatrixPage::Row : public juce::Component
{
    Row (MatrixPage& pg, int s) : page (pg), slot (s), pre ("s_slot" + juce::String (s)), bar (pg.proc.apvts, pre)
    {
        auto& a = page.proc.apvts;
        for (auto* cb : { &src, &dst, &dir }) { cb->setScrollWheelEnabled (false); addAndMakeVisible (*cb); }
        src.getProperties().set ("dot", true);
        dir.addItemList ({ "FORWARD", "BACKWARD", "BOTH" }, 1);
        fillGrouped (src, srcFamilies(), kModSrcNames);
        fillGrouped (dst, dstFamilies(), kModDstNames);
        srcAtt = std::make_unique<IdComboAttachment> (a, pre + "Src", src);
        dstAtt = std::make_unique<IdComboAttachment> (a, pre + "Dst", dst);
        dirAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (a, pre + "Dir", dir);
        addAndMakeVisible (bar);
        refresh();
    }
    int srcV() const { return juce::roundToInt (rawOf (page.proc.apvts, pre + "Src")); }
    int dstV() const { return juce::roundToInt (rawOf (page.proc.apvts, pre + "Dst")); }
    void refresh()
    {
        src.setColour (juce::ComboBox::textColourId, srcV() > 0 ? srcColour (srcV()).brighter (0.3f) : inkDim());
        dst.setColour (juce::ComboBox::textColourId, dstV() > 0 ? ink() : inkDim());
        bar.col = srcColour (srcV());
        bar.repaint();
    }
    void resized() override
    {
        const auto g = rowGeo (getWidth(), getHeight());
        src.setBounds (g.src); dst.setBounds (g.dst); dir.setBounds (g.dir); bar.setBounds (g.bar);
    }
    void paint (juce::Graphics& g) override
    {
        const auto geo = rowGeo (getWidth(), getHeight());
        drawWell (g, getLocalBounds().toFloat().reduced (0.f, 1.5f));
        g.setFont (bold (11.f)); g.setColour (inkDim());
        g.drawText (juce::String (slot), geo.num, juce::Justification::centred, false);
        const float v = rawOf (page.proc.apvts, pre + "Amt"); const int d = juce::roundToInt (rawOf (page.proc.apvts, pre + "Dir"));
        const int pc = juce::roundToInt (v * 100.f);
        g.setFont (bold (12.f)); g.setColour (srcV() > 0 && dstV() > 0 ? ink() : inkDim());
        g.drawText ((pc == 0 ? juce::String ("0") : (d == 0 ? "+" : d == 1 ? "-" : u8 ("\xc2\xb1")) + juce::String (pc)) + " %", geo.value, juce::Justification::centredRight, false);
        const auto lr = geo.live.toFloat();
        g.setColour (juce::Colour (0xff040404)); g.fillRoundedRectangle (lr, 4.f);
        g.setColour (trimC().withAlpha (0.3f)); g.drawRoundedRectangle (lr.reduced (0.5f), 4.f, 0.8f);
        if (srcV() > 0) drawSrcCurve (g, lr.reduced (4.f, 3.f), srcV(), page.proc.synth, page.proc.apvts, srcColour (srcV()), 1.4f);
        else { g.setFont (plain (10.f)); g.setColour (inkDim()); g.drawText ("NEW ROUTE", geo.live, juce::Justification::centred, false); }
        if (srcV() > 0 || dstV() > 0)
        {
            const auto c = geo.cross.toFloat().getCentre();
            g.setColour (look::cvRing.withAlpha (0.95f));
            g.drawLine (c.x - 4.5f, c.y - 4.5f, c.x + 4.5f, c.y + 4.5f, 2.f); g.drawLine (c.x + 4.5f, c.y - 4.5f, c.x - 4.5f, c.y + 4.5f, 2.f);
        }
    }
    void paintOverChildren (juce::Graphics& g) override
    {   // pastille de la source : une petite fiche de cable
        const auto c = juce::Point<float> ((float) src.getX() + 13.f, (float) src.getBounds().getCentreY());
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillEllipse (c.x - 5.5f, c.y - 5.5f, 11.f, 11.f);
        g.setColour (srcColour (srcV())); g.drawEllipse (c.x - 4.f, c.y - 4.f, 8.f, 8.f, 2.f);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (rowGeo (getWidth(), getHeight()).cross.contains (e.getPosition()) && (srcV() > 0 || dstV() > 0))     // effacer la route
        {
            auto& a = page.proc.apvts;
            setReal (a, pre + "Src", 0.f); setReal (a, pre + "Dst", 0.f); setReal (a, pre + "Amt", 0.f); setReal (a, pre + "Dir", 0.f);
        }
    }
    MatrixPage& page; int slot; juce::String pre;
    juce::ComboBox src, dst, dir;
    AmtBar bar;
    std::unique_ptr<IdComboAttachment> srcAtt, dstAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> dirAtt;
};

struct MatrixPage::Heads : public juce::Component
{
    Heads() { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        const auto geo = rowGeo (getWidth(), kRowH);
        g.setFont (bold (9.5f)); g.setColour (inkDim());
        auto col = [&] (const char* t, juce::Rectangle<int> r, juce::Justification j = juce::Justification::centredLeft) { g.drawText (t, r.getX() + 4, 0, r.getWidth(), getHeight(), j, false); };
        col ("#", geo.num.withX (0), juce::Justification::centred);
        col ("SOURCE", geo.src); col ("AMOUNT", geo.bar); col ("DESTINATION", geo.dst); col ("DIRECTION", geo.dir); col ("LIVE", geo.live);
    }
};

struct MatrixPage::Tile : public juce::Component
{
    Tile (MatrixPage& p, int s, const char* nm) : page (p), src (s), name (nm) {}
    bool isLfo() const { return src >= MsLfo1 && src <= MsLfo4; }
    bool busy() const { return false; }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced (1.f);
        const bool sel = page.selectedSrc() == src;
        const auto col = srcColour (src);
        drawWell (g, b);
        if (sel) { g.setColour (juce::Colour (look::T().led)); g.drawRoundedRectangle (b.reduced (0.5f), 3.f, 1.6f); }
        g.setFont (bold (11.f)); g.setColour ((sel ? juce::Colour (look::T().led).brighter (0.3f) : ink()).withMultipliedAlpha (busy() ? 0.4f : 1.f));
        g.drawText (name, 8, 5, getWidth() - 12, 14, juce::Justification::centredLeft, false);
        drawSrcCurve (g, { 8.f, 24.f, b.getWidth() - 14.f, b.getHeight() - 46.f }, src, page.proc.synth, page.proc.apvts, col.withMultipliedAlpha (busy() ? 0.35f : 1.f), 1.5f);
        int routes = 0;
        for (int s = 1; s <= kSlots; ++s) if (juce::roundToInt (rawOf (page.proc.apvts, slotId (s, "Src"))) == src && juce::roundToInt (rawOf (page.proc.apvts, slotId (s, "Dst"))) > 0) ++routes;
        juce::String foot;
        if (isLfo())
        {
            const juce::String pre ("s_l" + juce::String (src - MsLfo1 + 1));
            const int sy = juce::roundToInt (rawOf (page.proc.apvts, pre + "Sync"));
            const float hz = 0.05f * std::pow (20000.f, rawOf (page.proc.apvts, pre + "Rate"));
            foot = sy > 0 ? juce::String (kLfoDivNames[juce::jlimit (0, 13, sy)]) : juce::String (hz, hz < 10.f ? 2 : 1) + " Hz";
            if (routes > 0) foot << u8 (" \xc2\xb7 ") << routes << (routes > 1 ? " routes" : " route");
        }
        else if (busy()) foot = "LINK off : busy";
        else foot = routes > 0 ? juce::String (routes) + (routes > 1 ? " routes" : " route") : u8 ("\xe2\x80\x94");
        g.setFont (plain (10.f)); g.setColour (trimC());
        g.drawText (foot, 8, getHeight() - 19, getWidth() - 12, 14, juce::Justification::centredLeft, false);
    }
    void mouseUp (const juce::MouseEvent&) override { page.selectSource (src); }
    MatrixPage& page; int src; juce::String name;
};

// routes du LFO choisi, en etiquettes
struct MatrixPage::RouteTags : public juce::Component
{
    explicit RouteTags (MatrixPage& p) : page (p) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        int x = 0;
        g.setFont (bold (10.f));
        const auto col = srcColour (page.selectedSrc());
        bool any = false;
        for (int s = 1; s <= kSlots; ++s)
        {
            if (juce::roundToInt (rawOf (page.proc.apvts, slotId (s, "Src"))) != page.selectedSrc()) continue;
            const int d = juce::roundToInt (rawOf (page.proc.apvts, slotId (s, "Dst")));
            if (d <= 0) continue;
            const int dirv = juce::roundToInt (rawOf (page.proc.apvts, slotId (s, "Dir")));
            const int pc = juce::roundToInt (rawOf (page.proc.apvts, slotId (s, "Amt")) * 100.f);
            const auto t = juce::String (kModDstNames[d]) + "  " + (dirv == 0 ? "+" : dirv == 1 ? "-" : u8 ("\xc2\xb1")) + juce::String (pc) + " %";
            const int tw = juce::GlyphArrangement::getStringWidthInt (bold (10.f), t) + 16;
            if (x + tw > getWidth()) break;
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRoundedRectangle ((float) x, 1.f, (float) tw, (float) getHeight() - 2.f, 4.f);
            g.setColour (col.withAlpha (0.8f)); g.drawRoundedRectangle ((float) x + 0.5f, 1.5f, (float) tw - 1.f, (float) getHeight() - 3.f, 4.f, 1.f);
            g.setColour (col.brighter (0.35f)); g.drawText (t, x, 0, tw, getHeight(), juce::Justification::centred, false);
            x += tw + 6; any = true;
        }
        if (! any && ! modern::on) { g.setFont (plain (10.f)); g.setColour (inkDim()); g.drawText (juce::String ("no route yet : pick ") + kModSrcNames[page.selectedSrc()] + " as a source above", getLocalBounds(), juce::Justification::centredLeft, false); }
    }
    MatrixPage& page;
};

// grand apercu d'une source de jeu : la courbe reglee (velocite, aftertouch), la molette, ou l'enveloppe ENV 2
struct MatrixPage::BigCurve : public juce::Component
{
    explicit BigCurve (MatrixPage& p) : page (p) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat();
        g.setColour (juce::Colour (0xff050506)); g.fillRect (b);
        g.setColour (juce::Colour (0xff3a1c10));
        for (int i = 1; i < 4; ++i) { g.drawHorizontalLine ((int) (b.getY() + b.getHeight() * (float) i / 4.f), b.getX() + 2.f, b.getRight() - 2.f); g.drawVerticalLine ((int) (b.getX() + b.getWidth() * (float) i / 4.f), b.getY() + 2.f, b.getBottom() - 2.f); }
        const int s = page.selectedSrc();
        auto& a = page.proc.apvts;
        const auto in = b.reduced (14.f, 12.f);
        juce::Path p;
        auto plot = [&] (std::function<float (float)> f) { for (int k = 0; k <= 200; ++k) { const float u = (float) k / 200.f, y = in.getBottom() - juce::jlimit (0.f, 1.f, f (u)) * in.getHeight(); if (k == 0) p.startNewSubPath (in.getX() + u * in.getWidth(), y); else p.lineTo (in.getX() + u * in.getWidth(), y); } };
        juce::String note;
        if (s == MsVel) { const int c = juce::roundToInt (rawOf (a, "s_velCurve")); plot ([c] (float u) { return c == 1 ? u : std::pow (u, c == 0 ? 0.6f : 1.8f); }); note = "how hard you play  >  modulation"; }
        else if (s == MsChanAT || s == MsPolyAT) { plot ([this] (float u) { return page.proc.atShape (u); }); note = "key pressure  >  modulation"; }
        else if (s == MsWheel) { plot ([] (float u) { return u; }); note = "mod wheel position  >  modulation"; }
        else if (s == MsEnv3)
        {   // forme de l'enveloppe : A, D, S (tenue), R ; en LOOP, attaque / decay repetes pendant la tenue
            auto t = [&] (const char* id) { return 0.15f + 0.85f * rawOf (a, id); };
            const float ta = t ("s_e3A"), td = t ("s_e3D"), tr = t ("s_e3R"), sus = rawOf (a, "s_e3S");
            const bool loop = rawOf (a, "s_e3Loop") > 0.5f;
            const int reps = loop ? 3 : 1;
            const float hold = loop ? 0.f : 0.8f, tot = (ta + td) * (float) reps + hold + tr;
            const float x0 = in.getX(), w = in.getWidth(), yb = in.getBottom(), h = in.getHeight();
            float x = x0; p.startNewSubPath (x0, yb);
            for (int k = 0; k < reps; ++k) { x += w * ta / tot; p.lineTo (x, in.getY()); x += w * td / tot; p.lineTo (x, yb - sus * h); }
            x += w * hold / tot; p.lineTo (x, yb - sus * h); p.lineTo (x0 + w, yb);
            note = loop ? "ENV 3 : attack / decay looping while the key is held" : "ENV 3 : attack  decay  sustain  release";
        }
        g.setColour (juce::Colour (look::T().led).withAlpha (0.3f)); g.strokePath (p, juce::PathStrokeType (4.f));
        g.setColour (juce::Colour (look::T().led).brighter (0.3f)); g.strokePath (p, juce::PathStrokeType (1.8f));
        if (note.isNotEmpty()) { g.setColour (look::print.withAlpha (0.55f)); g.setFont (plain (10.f)); g.drawText (note, in.toNearestInt().removeFromTop (14), juce::Justification::centredLeft, false); }
        g.setColour (juce::Colour (0xffe9e5d8).withAlpha (0.6f)); g.drawRect (b, 1.2f);
    }
    MatrixPage& page;
};

MatrixPage::MatrixPage (ZephyrAudioProcessor& p) : proc (p)
{
    getProperties().set ("modernZone", true);                                // les potards affichent leur valeur
    auto mkUnit = [this] (const juce::String& t) { units.push_back (std::make_unique<ModuleUnit> (nullptr, -1, t, 100, true)); addAndMakeVisible (*units.back()); return units.back().get(); };
    uMx = mkUnit ("MODULATION MATRIX"); uSrc = mkUnit ("MODULATION SOURCES"); uLfo = mkUnit ("LFO 1"); uMac = mkUnit ("MACROS");

    heads = std::make_unique<Heads>(); uMx->addAndMakeVisible (*heads);
    rowView.setViewedComponent (&rowHolder, false);
    rowView.setScrollBarsShown (true, false);
    rowView.setScrollBarThickness (8);
    uMx->addAndMakeVisible (rowView);
    for (int s = 1; s <= kSlots; ++s) { rows.push_back (std::make_unique<Row> (*this, s)); rowHolder.addChildComponent (*rows.back()); }
    const char* names[] { "ALL", "OSC", "FILTER", "FX", "ARP", "OTHER" };
    for (int k = 0; k < 6; ++k)
    {
        auto* b = chips.add (new juce::TextButton (names[k]));
        b->setClickingTogglesState (true); b->setRadioGroupId (7171);
        b->onClick = [this, k] { filter = k; sig = {}; layoutRows(); };
        uMx->addAndMakeVisible (*b);
    }
    chips[0]->setToggleState (true, juce::dontSendNotification);
    uMx->layoutFn = [this] (juce::Rectangle<int> r)
    {
        int cx = r.getRight();
        for (int k = chips.size() - 1; k >= 0; --k) { const int cw = k == 2 ? 74 : (k == 5 ? 70 : 56); cx -= cw; chips[k]->setBounds (cx, r.getY() + 2, cw, 24); cx -= 4; }
        heads->setBounds (r.getX(), r.getY() + 30, r.getWidth() - 8, 16);
        rowView.setBounds (r.getX(), r.getY() + 48, r.getWidth(), r.getHeight() - 50);
        layoutRows();
    };

    const struct { int s; const char* n; } t[] { { MsLfo1, "LFO 1" }, { MsLfo2, "LFO 2" }, { MsLfo3, "LFO 3" }, { MsLfo4, "LFO 4" },
                                                 { MsEnv3, "ENV 3" }, { MsVel, "VELOCITY" }, { MsWheel, "WHEEL" }, { MsChanAT, "AFTERTOUCH" } };
    for (const auto& x : t) { tiles.push_back (std::make_unique<Tile> (*this, x.s, x.n)); uSrc->addAndMakeVisible (*tiles.back()); }
    uSrc->layoutFn = [this] (juce::Rectangle<int> r)
    {
        const int tw = (r.getWidth() - 3 * 8) / 4, th = (r.getHeight() - 8) / 2;
        for (size_t k = 0; k < tiles.size(); ++k) tiles[k]->setBounds (r.getX() + (int) (k % 4) * (tw + 8), r.getY() + (int) (k / 4) * (th + 8), tw, th);
    };

    tags = std::make_unique<RouteTags> (*this); uLfo->addAndMakeVisible (*tags);
    bigCurve = std::make_unique<BigCurve> (*this); uLfo->addChildComponent (*bigCurve);
    lfoSync = std::make_unique<juce::ComboBox>(); lfoSync->setScrollWheelEnabled (false);
    for (int d = 0; d < 14; ++d) lfoSync->addItem (kLfoDivNames[d], d + 1);
    uLfo->addChildComponent (*lfoSync);
    retrig = std::make_unique<LedToggle>(); retrig->setButtonText ("RETRIG");
    uLfo->addChildComponent (*retrig);
    link = std::make_unique<LedToggle>(); link->setButtonText ("LOOP");                // v10 : ENV 3 en boucle (attaque / decay) tant que la touche est tenue
    linkAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "s_e3Loop", *link);
    uLfo->addChildComponent (*link);
    uLfo->layoutFn = [this] (juce::Rectangle<int> r)
    {
        {   // la plaque rend tous ses enfants visibles a chaque mise en page : on remet ce qui depend de la source choisie
            const bool lfo = selSrc >= MsLfo1 && selSrc <= MsLfo4;
            bigCurve->setVisible (! lfo); lfoSync->setVisible (lfo); retrig->setVisible (lfo); link->setVisible (selSrc == MsEnv3);
        }
        const int rx = r.getRight() - 186;
        const int lw = rx - 12 - r.getX(), comboH = edCombos.empty() ? 0 : 32;
        tags->setBounds (r.getX(), r.getY(), lw, 22);
        const int waveH = waveSel != nullptr ? 34 : 0;
        const juce::Rectangle<int> view (r.getX(), r.getY() + 30, lw, r.getHeight() - 32 - comboH - waveH);
        if (waveSel != nullptr) waveSel->setBounds (r.getX(), view.getBottom() + 4, lw, 30);
        if (lfoView != nullptr) lfoView->setBounds (view);
        bigCurve->setBounds (view);
        for (size_t k = 0; k < edCombos.size(); ++k)
        {
            const int cw = (lw - 8 * ((int) edCombos.size() - 1)) / (int) edCombos.size();
            edCombos[k]->setBounds (r.getX() + (int) k * (cw + 8), r.getBottom() - 28, cw, 26);
        }
        for (size_t k = 0; k < lfoKnobs.size(); ++k) lfoKnobs[k]->setBounds (rx + (int) (k % 2) * 93, r.getY() + (int) (k / 2) * 98, 92, 96);
        lfoSync->setBounds (rx + 4, r.getBottom() - 62, 178, 26);
        retrig->setBounds (rx + 4, r.getBottom() - 32, 178, 30);
        link->setBounds (rx + 4, r.getBottom() - 32, 178, 30);
    };

    for (int m = 1; m <= kMacros; ++m)
    {
        auto k = std::make_unique<KnobUnit> (proc.apvts, "s_m" + juce::String (m), "MACRO " + juce::String (m), "0", "10");
        const int cc = 15 + m;
        juce::ignoreUnused (cc);                                                         // v10 : plus de mention CC sous les macros (la valeur, comme les autres potards)
        uMac->addAndMakeVisible (*k);
        macroKnobs.push_back (std::move (k));
    }
    uMac->layoutFn = [this] (juce::Rectangle<int> r)
    {
        const int mw = r.getWidth() / 4, mh = r.getHeight() / 2;
        for (size_t k = 0; k < macroKnobs.size(); ++k) macroKnobs[k]->setBounds (r.getX() + (int) (k % 4) * mw, r.getY() + (int) (k / 4) * mh, mw, mh);
    };
    selectSource (MsLfo1);
    startTimerHz (30);
}

MatrixPage::~MatrixPage() { stopTimer(); }

void MatrixPage::selectSource (int src)
{   // v10 : clic sur une tuile : on regle la source (LFO, enveloppe ENV 2, velocite, aftertouch, molette)
    selSrc = src;
    const bool lfo = src >= MsLfo1 && src <= MsLfo4;
    if (lfoView != nullptr) { uLfo->removeChildComponent (lfoView.get()); lfoView.reset(); }
    if (waveSel != nullptr) { uLfo->removeChildComponent (waveSel.get()); waveSel.reset(); }
    for (auto& k : lfoKnobs) uLfo->removeChildComponent (k.get());
    for (auto& c : edCombos) uLfo->removeChildComponent (c.get());
    edComboAtt.clear(); edCombos.clear(); lfoKnobs.clear(); syncAtt.reset(); retrigAtt.reset();
    auto& ap = proc.apvts;
    auto mkK = [&] (const juce::String& id, const char* txt) { lfoKnobs.push_back (std::make_unique<KnobUnit> (ap, id, txt, "0", "10")); uLfo->addAndMakeVisible (*lfoKnobs.back()); return lfoKnobs.back().get(); };
    auto pct = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + " %"; };
    auto secT = [] (double v) { const double t = 0.001 * std::pow (5000.0, v); return t < 1.0 ? juce::String (juce::roundToInt (t * 1000.0)) + " ms" : juce::String (t, 2) + " s"; };
    auto combo = [&] (const juce::StringArray& items, int sel, std::function<void (int)> onPick)
    {
        edCombos.push_back (std::make_unique<juce::ComboBox>());
        auto* c = edCombos.back().get();
        c->setScrollWheelEnabled (false); c->addItemList (items, 1); c->setSelectedId (sel + 1, juce::dontSendNotification);
        c->onChange = [c, onPick] { onPick (c->getSelectedId() - 1); };
        uLfo->addAndMakeVisible (*c);
        return c;
    };
    juce::String title (kModSrcNames[src]);
    if (lfo)
    {
        const int i = src - MsLfo1;
        const juce::String pre ("s_l" + juce::String (i + 1));
        lfoView = std::make_unique<LfoView> (ap, pre + "Wave", pre + "Slew", &proc.synth, i);
        uLfo->addAndMakeVisible (*lfoView);
        auto* rate = mkK (pre + "Rate", "RATE");
        rate->valueText = [&ap, pre] (double v)
        {
            const int sy = juce::roundToInt (rawOf (ap, pre + "Sync"));
            if (sy > 0) return juce::String (kLfoDivNames[juce::jlimit (0, 13, sy)]);
            const double hz = 0.05 * std::pow (20000.0, v);
            return juce::String (hz, hz < 10.0 ? 2 : (hz < 100.0 ? 1 : 0)) + " Hz";
        };
        waveSel = std::make_unique<SegmentSelector> (ap, pre + "Wave", juce::StringArray { "SIN", "TRI", "SAW", "SQR", "S&H" });   // v10 : 5 boutons a icone (le petit potard cranté etait illisible)
        uLfo->addAndMakeVisible (*waveSel);
        mkK (pre + "Slew", "SLEW");
        mkK (pre + "Fade", "FADE")->valueText = [] (double v) { return juce::String (v * 4.0, 1) + " s"; };
        syncAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (ap, pre + "Sync", *lfoSync);
        retrigAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (ap, pre + "Trig", *retrig);
    }
    else if (src == MsVel)
    {
        title = "VELOCITY";
        mkK ("s_velAmp", "TO VOLUME")->valueText = pct;
        mkK ("s_fmVel", "TO FM")->valueText = pct;
        edCombos.push_back (std::make_unique<juce::ComboBox>());             // suit le parametre (preset, automation)
        auto* c = edCombos.back().get();
        c->setScrollWheelEnabled (false); c->addItemList ({ "Curve : soft", "Curve : linear  (default)", "Curve : hard" }, 1);
        edComboAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (ap, "s_velCurve", *c));
        uLfo->addAndMakeVisible (*c);
    }
    else if (src == MsChanAT)
    {
        title = "AFTERTOUCH";
        mkK ("s_vibAT", "TO VIBRATO")->valueText = pct;
        mkK ("s_fmAT", "TO FM")->valueText = pct;
        auto& pr = proc;
        combo ({ "Curve : linear", "Curve : exponential", "Curve : logarithmic", "Curve : S" }, pr.atCurve.load(), [&pr] (int k) { pr.atCurve.store (k); pr.settingChanged(); });
        combo ({ "Response : instant", "Response : fast", "Response : medium", "Response : slow", "Response : slower", "Response : very slow" }, pr.atSpeed.load(), [&pr] (int k) { pr.atSpeed.store (k); pr.settingChanged(); });
    }
    else if (src == MsWheel)
    {
        title = "MOD WHEEL";
        mkK ("s_vibWheel", "TO VIBRATO")->valueText = pct;
        edCombos.push_back (std::make_unique<juce::ComboBox>());
        auto* c = edCombos.back().get();
        c->setScrollWheelEnabled (false);
        for (int k = 1; k <= 24; ++k) c->addItem ("Pitch bend : +/-" + juce::String (k) + " st", k);
        edComboAtt.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (ap, "s_bendRange", *c));
        uLfo->addAndMakeVisible (*c);
    }
    else if (src == MsEnv3)
    {
        title = "ENV 3  (free envelope)";
        mkK ("s_e3A", "ATTACK")->valueText = secT; mkK ("s_e3D", "DECAY")->valueText = secT;
        mkK ("s_e3S", "SUSTAIN")->valueText = pct; mkK ("s_e3R", "RELEASE")->valueText = secT;
    }
    shownLink = rawOf (ap, "s_envLink") > 0.5f;
    bigCurve->setVisible (! lfo);
    lfoSync->setVisible (lfo); retrig->setVisible (lfo);
    link->setVisible (src == MsEnv3);
    uLfo->title = title;
    uLfo->resized(); uLfo->repaint();
    bigCurve->repaint();
    for (auto& t : tiles) t->repaint();
}

juce::String MatrixPage::rowSignature() const
{
    juce::String s (filter);
    for (int k = 1; k <= kSlots; ++k) s << ";" << juce::roundToInt (rawOf (proc.apvts, slotId (k, "Src"))) << "," << juce::roundToInt (rawOf (proc.apvts, slotId (k, "Dst")));
    return s;
}

void MatrixPage::layoutRows()
{
    std::vector<Row*> vis;
    Row* empty = nullptr;                                                          // une ligne libre « new route », toujours en bas de la liste
    used = 0;
    for (auto& r : rows)
    {
        const int s = r->srcV(), d = r->dstV();
        if (s > 0 && d > 0) ++used;
        bool show = false;
        if (s > 0 || d > 0) show = filter == 0 || chipOfDst (d) == filter;
        else if (empty == nullptr && filter == 0) empty = r.get();
        r->setVisible (show);
        if (show) vis.push_back (r.get());
    }
    if (empty != nullptr) { empty->setVisible (true); vis.push_back (empty); }
    const int w = rowView.getMaximumVisibleWidth();
    rowHolder.setSize (w, juce::jmax (1, (int) vis.size() * kRowH));
    for (size_t k = 0; k < vis.size(); ++k) { vis[k]->setBounds (0, (int) k * kRowH, w, kRowH - 2); vis[k]->refresh(); }
    sig = rowSignature();
    const juce::String t = "MODULATION MATRIX   " + juce::String (used) + " / " + juce::String (kSlots) + " USED";
    if (uMx->title != t) { uMx->title = t; uMx->repaint(); }
}

void MatrixPage::timerCallback()
{
    if (! isShowing()) return;
    ++tick;
    for (auto& t : tiles) if (t->isLfo()) t->repaint();
    for (auto& r : rows) if (r->isVisible() && r->srcV() >= MsLfo1 && r->srcV() <= MsLfo4) r->repaint (rowGeo (r->getWidth(), r->getHeight()).live);
    if (tick % 3 == 0)
    {
        if (rowSignature() != sig) layoutRows();
        for (auto& r : rows) if (r->isVisible()) { r->refresh(); r->repaint(); }
        tags->repaint();
        if (bigCurve->isVisible()) bigCurve->repaint();
        for (int m = 0; m < kMacros; ++m)                                                // noms des macros (clic droit > Renommer)
        {
            const juce::String nm = proc.macroName (m).isNotEmpty() ? proc.macroName (m) : "MACRO " + juce::String (m + 1);
            if (macroKnobs[(size_t) m]->text != nm) { macroKnobs[(size_t) m]->text = nm; macroKnobs[(size_t) m]->repaint(); }
        }
        if (tick % 15 == 0) for (auto& t : tiles) if (! t->isLfo()) t->repaint();
    }
}

void MatrixPage::resized()
{
    const int W = getWidth(), H = getHeight(), gap = 8, botH = 296;
    uMx->fullHeight = H - botH - gap;
    uMx->setBounds (10, 0, W - 20, uMx->fullHeight);
    const int by = uMx->getBottom() + gap, bh = H - by;
    const int srcW = 440, lfoW = 600;
    for (auto* u : { uSrc, uLfo, uMac }) u->fullHeight = bh;
    uSrc->setBounds (10, by, srcW, bh);
    uLfo->setBounds (uSrc->getRight() + gap, by, lfoW, bh);
    uMac->setBounds (uLfo->getRight() + gap, by, W - 10 - (uLfo->getRight() + gap), bh);
    paintFacade (tex, W, H, false);
}

void MatrixPage::paint (juce::Graphics& g) { g.drawImageAt (tex, 0, 0); }
void MatrixPage::rebuild() { paintFacade (tex, getWidth(), getHeight(), false); repaint(); for (auto& u : units) u->repaint(); }

// ---------------------------------------------------------------- fenetre : onglets (synthe) + mise a l'echelle

int SynthEditor::designHeight() const { return ZEPHYR_SYNTH ? 30 + kFxH : kFxH; }
int SynthEditor::designWidth() const  { return kDesignW + 2 * WoodFrame::kFlank; }

SynthEditor::SynthEditor (ZephyrAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
#if ZEPHYR_SYNTH
      fx (p, "ZEPHYR", "12-VOICE VINTAGE POLYSYNTH + EFFECTS RACK")
#else
      fx (p)
#endif
{
    setLookAndFeel (&laf);
    addAndMakeVisible (content);
    content.addAndMakeVisible (wood);                                   // flancs en bois aussi sur Zephyr FX
    content.addAndMakeVisible (fx);
    fx.onThemeChanged = [this] { if (synthPanel != nullptr) synthPanel->rebuild(); if (arpPanel != nullptr) arpPanel->rebuild(); if (matrixPage != nullptr) matrixPage->rebuild(); repaint(); };
    fx.dialogHost = &content;
#if ZEPHYR_SYNTH
    synthPanel = std::make_unique<SynthPanel> (p, 0);
    content.addAndMakeVisible (*synthPanel);
    arpPanel = std::make_unique<SynthPanel> (p, 1);
    content.addChildComponent (*arpPanel);
    for (auto* b : { &synthTab, &arpTab, &fxTab })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (4242);
        content.addAndMakeVisible (*b);
    }
    synthTab.onClick = [this] { showTab (0); };
    arpTab.onClick   = [this] { showTab (1); };
    fxTab.onClick    = [this] { showTab (2); };
    matrix = std::make_unique<MatrixDrawer> (p.apvts);
    content.addChildComponent (*matrix);
    matrixBtn.setClickingTogglesState (true);
    content.addAndMakeVisible (matrixBtn);
    matrixPage = std::make_unique<MatrixPage> (p);
    content.addChildComponent (*matrixPage);
    settingsPage = makeSettingsPage (p);
    content.addChildComponent (*settingsPage);
    fx.onSettingsTab = [this] { showTab (4); };
    fx.onStyleChanged = [this] { configureMatrixBtn(); if (arpPanel != nullptr) arpPanel->resized(); };
    synthTab.setToggleState (true, juce::dontSendNotification);
    showTab (0);
    configureMatrixBtn();
    if (const char* ong = std::getenv ("FOUDRE_ONGLET")) { const int t = juce::jlimit (0, modern::on ? 3 : 2, std::atoi (ong)); showTab (t); (t == 0 ? synthTab : t == 1 ? arpTab : t == 2 ? fxTab : matrixBtn).setToggleState (true, juce::dontSendNotification); }   // banc d'essai (foudre-banc capture --onglet) ; jamais defini dans un DAW
#endif

    const int dh = designHeight();
    float s = 1.f;                                                  // taille initiale : tient dans l'ecran
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        s = juce::jmin (1.f, (float) (d->userArea.getHeight() - 90) / (float) dh, (float) (d->userArea.getWidth() - 20) / (float) designWidth());
    s = juce::jmax (0.6f, s);
    constrainer.setFixedAspectRatio ((double) designWidth() / (double) dh);
    constrainer.setSizeLimits (designWidth() * 6 / 10, dh * 6 / 10, designWidth() * 3 / 2, dh * 3 / 2);
    setConstrainer (&constrainer);
    setResizable (true, true);
    setSize (juce::roundToInt ((float) designWidth() * s), juce::roundToInt ((float) dh * s));
}

SynthEditor::~SynthEditor() { setLookAndFeel (nullptr); }

void SynthEditor::configureMatrixBtn()
{
    if (matrix == nullptr) return;
    if (modern::on)                                                             // v10 : MATRIX devient un vrai onglet
    {
        matrix->setVisible (false);
        matrixBtn.setClickingTogglesState (true);
        matrixBtn.setRadioGroupId (4242);
        matrixBtn.setToggleState (curTab == 3, juce::dontSendNotification);
        matrixBtn.onClick = [this] { showTab (3); };
        auto& sb = fx.settingsButton(); sb.setClickingTogglesState (true); sb.setRadioGroupId (4242); sb.setToggleState (curTab == 4, juce::dontSendNotification);   // v10 : SETTINGS = onglet
    }
    else
    {
        matrixBtn.setRadioGroupId (0);
        matrixBtn.setToggleState (false, juce::dontSendNotification);
        matrixBtn.setClickingTogglesState (true);
        matrixBtn.onClick = [this] { matrix->setVisible (matrixBtn.getToggleState()); matrix->toFront (false); };
        auto& sb = fx.settingsButton(); sb.setRadioGroupId (0); sb.setToggleState (false, juce::dontSendNotification); sb.setClickingTogglesState (false);
        if (curTab >= 3) { synthTab.setToggleState (true, juce::dontSendNotification); showTab (0); }
    }
    showTab (curTab);
}

void SynthEditor::showTab (int t)
{
    curTab = t;
    if (matrixPage != nullptr) matrixPage->setVisible (t == 3 && modern::on);
    if (settingsPage != nullptr) settingsPage->setVisible (t == 4 && modern::on);
    if (modern::on)                                                             // un seul onglet allume (SETTINGS n'est pas forcement dans la meme rangee)
    {
        fx.settingsButton().setToggleState (t == 4, juce::dontSendNotification);
        if (t == 4) for (auto* b : { &synthTab, &arpTab, &fxTab, &matrixBtn }) b->setToggleState (false, juce::dontSendNotification);
    }
    if (synthPanel != nullptr) synthPanel->setVisible (t == 0);
    if (arpPanel != nullptr) arpPanel->setVisible (t == 1);
    fx.setDrawerTogglesVisible (t == 2);
    look::fxPageShown = t == 2;
    fx.repaint();
}

void SynthEditor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (look::T().panelBot)); }

void SynthEditor::resized()
{
    const int dh = designHeight();
    content.setTransform ({});
    content.setBounds (0, 0, designWidth(), dh);
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) designWidth()));
#if ZEPHYR_SYNTH
    synthTab.setBounds (34, 3, 170, 24);
    arpTab.setBounds (210, 3, 170, 24);
    fxTab.setBounds (386, 3, 170, 24);
    matrixBtn.setBounds (562, 3, 170, 24);
    wood.setBounds (0, 0, designWidth(), dh);
    const int fl = WoodFrame::kFlank, iw = designWidth() - 2 * fl;
    fx.setBounds (fl, 30, iw, kFxH);
    synthPanel->setBounds (fl, 30 + kHeaderH + 4, iw, kFxH - kHeaderH - 4);
    arpPanel->setBounds (fl, 30 + kHeaderH + 4, iw, kFxH - kHeaderH - 4);
    matrixPage->setBounds (fl, 30 + kHeaderH + 4, iw, kFxH - kHeaderH - 4);
    settingsPage->setBounds (fl, 30 + kHeaderH + 4, iw, kFxH - kHeaderH - 4);
    matrix->setBounds (562, 32, 640, 42 + kSlots * 32 + 10);
    matrix->toFront (false);
#else
    wood.setBounds (0, 0, designWidth(), dh);
    fx.setBounds (WoodFrame::kFlank, 0, designWidth() - 2 * WoodFrame::kFlank, kFxH);
#endif
}
