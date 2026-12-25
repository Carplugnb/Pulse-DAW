#pragma once

#include "AppSettings.h"
#include "Components.h"
#include "Haptics.h"
#include "Icons.h"
#include "../engine/Session.h"
#include "../plugins/drums/PulseDrums.h"
#include "../plugins/sounds/Patch.h"
#include "SoundMenu.h"

namespace pd
{

/** 새 트랙 (+ 를 손가락으로 눌렀을 때의 창). 위: 큰 칸 넷 (녹음 · 드럼 · 파일 · 밴드). 아래: 소리 고르기 — 갈래 칩과 목록.
    소리를 톡 하면 그 소리로 트랙이 생기고 짧게 들려준다. 처음 보이는 갈래는 '최근' 이라, 자주 쓰는 소리는 + 다음 한 번이면 된다.
    자주 쓰지 않는 것(다른 신스 · 묶음 · 코드 트랙)은 '더 보기' 의 메뉴에 있다. */
class AddTrackPage : public juce::Component, public ui::SheetContent, private juce::ListBoxModel
{
public:
    struct Actions
    {
        std::function<void()> record, drums, files, band, more;
        std::function<void (const juce::String& id, const juce::String& name)> sound; // 드럼 킷은 "kit:<킷>", 노래하는 목소리는 "voice:…"
    };

    explicit AddTrackPage (Actions a) : actions_ (std::move (a))
    {
        const auto u8 = ui::u8;
        addTile (u8 ("녹음"), u8 ("목소리 · 기타"), icons::Track::audio, theme::accent, actions_.record);
        addTile (u8 ("드럼"), u8 ("패드 16개"), icons::Track::drums, trackPaletteColour (4), actions_.drums);
        addTile (u8 ("파일"), u8 ("오디오 · MIDI"), icons::Track::file, trackPaletteColour (2), actions_.files);
        addTile (u8 ("밴드"), u8 ("알아서 연주"), icons::Track::band, trackPaletteColour (5), actions_.band);

        addGroup ("recent", settings::recentSounds().isEmpty() ? u8 ("추천") : u8 ("최근"));
        for (const auto& c : sounds::PatchBank::get().categories())
            addGroup (c.id, c.name);
        addGroup ("kits", u8 ("드럼 킷"));
        addGroup ("voices", u8 ("노래하는 목소리"));
        chipsView_.setViewedComponent (&chipsContent_, false);
        chipsView_.setScrollBarsShown (false, false, false, true);
        chipsView_.setScrollOnDragMode (juce::Viewport::ScrollOnDragMode::all);
        addAndMakeVisible (chipsView_);

        list_.setModel (this);
        list_.setRowHeight (rowHeight);
        list_.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        list_.setOutlineThickness (0);
        addAndMakeVisible (list_);

        ui::style (more_, ui::Variant::ghost);
        more_.onClick = [this] { actions_.more(); };
        addAndMakeVisible (more_);
        showGroup ("recent");
    }

    int preferredHeight (int width) override { return tilesHeight (width) + 48 + 6 * rowHeight + moreHeight() + theme::space::l; }

    /** 갈래 하나를 펼친다 */
    void showGroup (const juce::String& id)
    {
        group_ = id;
        rows_.clear();
        const auto& bank = sounds::PatchBank::get();
        const auto kitName = [] (const juce::String& kit) -> juce::String
        {
            for (const auto& k : drums::PulseDrumsProcessor::presets())
                if (kit == juce::String::fromUTF8 (k.id))
                    return juce::String::fromUTF8 (k.name) + ui::u8 (" 킷");
            return {};
        };
        if (id == "kits")
        {
            for (const auto& k : drums::PulseDrumsProcessor::presets())
                if (const auto kit = juce::String::fromUTF8 (k.id); ! kit.startsWith ("synth"))
                    rows_.push_back ({ "kit:" + kit, kitName (kit), drums::PulseDrumsProcessor::isRecorded (kit) ? ui::u8 ("녹음한 진짜 드럼") : ui::u8 ("전자 드럼") });
        }
        else if (id == "voices")
        {
            for (const auto& v : voiceItems())
                rows_.push_back ({ v.id, v.name, v.about });
        }
        else if (id == "recent")
        {
            auto ids = settings::recentSounds();
            // 모자라면 두루 쓰는 소리로 채운다
            for (const auto* s : { "grand", "tine", "finger", "clean", "strings", "warmpad", "supersaw", "kit:studio" })
                if (ids.size() < 10)
                    ids.addIfNotAlreadyThere (s);
            for (const auto& s : ids)
            {
                if (s.startsWith ("kit:"))
                {
                    if (const auto name = kitName (s.substring (4)); name.isNotEmpty())
                        rows_.push_back ({ s, name, ui::u8 ("드럼 킷") });
                }
                else if (s.startsWith ("voice:"))
                {
                    const auto what = s.fromFirstOccurrenceOf (":", false, false);
                    if (what.isEmpty() || what.startsWith ("#") || folders::voices().getChildFile (what).isDirectory())
                        rows_.push_back ({ s, what.isEmpty() ? ui::u8 ("로봇 목소리") : what.startsWith ("#") ? what.substring (1) : what.fromLastOccurrenceOf ("/", false, false), ui::u8 ("노래하는 목소리") });
                }
                else if (const auto* p = bank.find (s))
                    rows_.push_back ({ s, p->name, p->about });
            }
        }
        else
            for (const auto& p : bank.patches())
                if (p.category == id)
                    rows_.push_back ({ p.id, p.name, p.about });

        for (int i = 0; i < chips_.size(); ++i)
            chips_[i]->setToggleState (groups_[i] == id, juce::dontSendNotification);
        layoutChips();
        list_.updateContent();
        list_.setVerticalPosition (0.0); // scrollToEnsureRowIsOnscreen 은 아직 크기가 없을 때(창을 막 만들 때) 한 줄 내려간다
        list_.repaint();
    }

    // 시험용
    int numTiles() const { return tiles_.size(); }
    juce::Button* tile (int i) const { return tiles_[i]; }
    int numRows() const { return (int) rows_.size(); }
    juce::String rowName (int i) const { return rows_[(size_t) i].name; }
    void chooseRow (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) rows_.size()))
            return;
        const auto r = rows_[(size_t) i]; // 고르면 이 창이 닫힌다: 베껴 두고
        haptics::tick();
        const auto choose = actions_.sound;
        choose (r.id, r.name);
    }
    juce::ListBox& soundList() { return list_; }
    juce::Button& moreButton() { return more_; }

    void resized() override
    {
        auto r = getLocalBounds().reduced (theme::space::m, 0);
        r.removeFromTop (theme::space::xs);
        // 낮은 화면(눕힌 폰)에서는 큰 칸을 왼쪽에 세로로 두 줄, 목록은 오른쪽에
        const auto low = getHeight() < 300 && getWidth() >= 480;
        auto tiles = low ? r.removeFromLeft (juce::jmin (260, r.getWidth() * 2 / 5)) : r.removeFromTop (tilesHeight (getWidth()) - theme::space::s);
        const auto cols = low || getWidth() < 420 ? 2 : 4;
        const auto rows = 4 / cols;
        if (low)
        {
            more_.setBounds (tiles.removeFromBottom (moreHeight()));
            r.removeFromLeft (theme::space::m);
        }
        const auto w = tiles.getWidth() / cols, h = tiles.getHeight() / rows;
        for (int i = 0; i < tiles_.size(); ++i)
            tiles_[i]->setBounds (tiles.getX() + (i % cols) * w, tiles.getY() + (i / cols) * h, w, h);
        if (! low)
        {
            r.removeFromTop (theme::space::s);
            more_.setBounds (r.removeFromBottom (moreHeight()));
        }
        chipsView_.setBounds (r.removeFromTop (44));
        layoutChips();
        list_.setBounds (r);
    }

private:
    static constexpr int rowHeight = 48;
    static int moreHeight() { return theme::density::pick (theme::size::touch, theme::size::control); }
    static int tilesHeight (int width) { return (width < 420 ? 2 * 68 : 76) + theme::space::s; }

    /** 큰 칸 하나: 그림 · 이름 · 무엇인지 */
    struct Tile : public juce::Button
    {
        Tile (const juce::String& n, const juce::String& a, icons::Track k, juce::Colour c) : juce::Button (n), about (a), kind (k), colour (c) { setWantsKeyboardFocus (false); }
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            g.setColour (theme::raised.interpolatedWith (theme::text, down ? 0.12f : over ? 0.06f : 0.0f));
            g.fillRoundedRectangle (r, 16.0f);
            r = r.reduced (12.0f, 8.0f);
            if (r.getWidth() < 110.0f && r.getHeight() >= 66.0f)
            {
                // 좁은 칸은 그림을 위에, 글자를 그 아래에 (옆에 두면 '목소리 · …' 처럼 잘린다)
                icons::drawTrack (g, r.removeFromTop (24.0f).withWidth (24.0f), kind, colour);
                r = r.withTrimmedTop (2.0f).withHeight (juce::jmin (40.0f, r.getHeight() - 2.0f));
            }
            else
            {
                icons::drawTrack (g, r.removeFromLeft (28.0f).withSizeKeepingCentre (24.0f, 24.0f), kind, colour);
                r.removeFromLeft (10.0f);
            }
            g.setColour (theme::text);
            g.setFont (theme::font (theme::type::body, true));
            g.drawText (getButtonText(), r.removeFromTop (r.getHeight() * 0.55f), juce::Justification::bottomLeft, true);
            g.setColour (theme::textDim);
            g.setFont (theme::small (theme::type::caption));
            g.drawText (about, r, juce::Justification::topLeft, true);
        }
        juce::String about;
        icons::Track kind;
        juce::Colour colour;
    };

    void addTile (const juce::String& name, const juce::String& about, icons::Track kind, juce::Colour colour, std::function<void()>& action)
    {
        auto* t = tiles_.add (new Tile (name, about, kind, colour));
        t->setTitle (name + ", " + about);
        t->onClick = [&action] { haptics::tick(); const auto run = action; run(); };
        addAndMakeVisible (t);
    }

    void addGroup (const juce::String& id, const juce::String& name)
    {
        auto* chip = chips_.add (new ui::Chip (name));
        chip->setClickingTogglesState (false);
        chip->onClick = [this, id] { haptics::tick(); showGroup (id); };
        chipsContent_.addAndMakeVisible (chip);
        groups_.add (id);
    }

    void layoutChips()
    {
        int x = 0;
        const auto h = chipsView_.getHeight();
        for (auto* c : chips_)
        {
            const auto w = (int) std::ceil (juce::GlyphArrangement::getStringWidth (theme::font (theme::type::label, true), c->getButtonText())) + (c->getToggleState() ? 48 : 28);
            c->setBounds (x, 0, w, h);
            x += w + 8;
        }
        chipsContent_.setSize (juce::jmax (x - 8, 0), h);
    }

    int getNumRows() override { return (int) rows_.size(); }
    juce::String getNameForRow (int row) override { return juce::isPositiveAndBelow (row, (int) rows_.size()) ? rows_[(size_t) row].name : juce::String(); }
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
    {
        if (! juce::isPositiveAndBelow (row, (int) rows_.size()))
            return;
        const auto& s = rows_[(size_t) row];
        auto r = juce::Rectangle<int> (width, height).reduced (theme::space::s, theme::space::xxs);
        icons::draw (g, icons::Kind::plus, r.removeFromRight (28).withSizeKeepingCentre (18, 18).toFloat(), theme::textDim);
        g.setColour (theme::text);
        g.setFont (theme::font (theme::type::label, true));
        g.drawText (s.name, r.removeFromTop (r.getHeight() / 2 + 1), juce::Justification::bottomLeft, true);
        g.setColour (theme::textDim);
        g.setFont (theme::small (theme::type::caption));
        g.drawText (s.about, r, juce::Justification::topLeft, true);
        g.setColour (theme::separator);
        g.fillRect (theme::space::s, height - 1, width - 2 * theme::space::s, 1);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override { chooseRow (row); }

    struct Row { juce::String id, name, about; };
    Actions actions_;
    juce::OwnedArray<Tile> tiles_;
    juce::Viewport chipsView_;
    juce::Component chipsContent_;
    juce::OwnedArray<ui::Chip> chips_;
    juce::StringArray groups_;
    juce::String group_;
    std::vector<Row> rows_;
    juce::ListBox list_;
    juce::TextButton more_ { ui::u8 ("더 보기 · 다른 신스 · 묶음 · 코드 트랙") };
};

} // namespace pd
