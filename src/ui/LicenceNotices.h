#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/orchestra/OrchestraProcessor.h"
#include "../plugins/orchestra/OrchestraLibrary.h"
#include "AppSettings.h"
#include "Components.h"

/** 악기 라이선스 고지 (docs/INSTRUMENT_NOTICES.md).
    - 처음 불러올 때: 그 악기(샘플 라이브러리는 묶음별)를 이 기기에서 처음 쓰면 한 번 보여 준다. '다시 보지 않기'는 묶음별로 기억.
    - 내보낼 때: 내보내기 화면에 이 곡에 쓰인 악기와 고지, 샘플 라이브러리가 쓰였으면 한 줄 안내.
    Pulse는 완전 무료 앱이고, 샘플 라이브러리를 앱·업데이트 서버에 넣어 배포하지 않는다. */
namespace pd::notices
{
struct Item
{
    juce::String key;      // "pack:vpo", "engine:sfizz", "builtin:dexed"
    juce::String title;    // juce::String::fromUTF8 ("Pulse Orchestra · VPO")
    juce::String licence;  // "CC0 1.0"
    juce::String text;     // 고지문
    bool sampleLibrary = false;
};

inline juce::String gplText (const BuiltInPlugin& b)
{
    return b.name + juce::String::fromUTF8 (" — ") + b.manufacturer + juce::String::fromUTF8 (" · ") + b.licence + "\n"
         + juce::String::fromUTF8 ("이 악기로 만든 소리와 곡은 사용자의 것이에요 (라이선스는 프로그램 코드에만 걸려요). "
                                   "소스 코드는 Pulse 저장소의 third_party 폴더에 있고, 앱 정보의 오픈소스 목록에서 볼 수 있어요.");
}

/** 플러그인 하나가 쓰는 고지 (내장 악기만. 외부 플러그인은 각자 설치할 때 동의한 조건을 따른다). */
inline std::vector<Item> forPlugin (te::Plugin& p)
{
    std::vector<Item> out;
    auto* ext = dynamic_cast<te::ExternalPlugin*> (&p);
    auto* wrapped = ext != nullptr ? dynamic_cast<WrappedProcessor*> (ext->getAudioPluginInstance()) : nullptr;
    if (wrapped == nullptr || wrapped->info() == nullptr || ! wrapped->info()->isInstrument)
        return out;
    const auto& b = *wrapped->info();

    if (auto* orch = dynamic_cast<orchestra::OrchestraProcessor*> (&wrapped->inner()))
    {
        const auto packId = orch->instrument().packId;
        if (auto* pack = orchestra::findPack (packId))
            out.push_back ({ "pack:" + pack->id, juce::String::fromUTF8 ("Pulse Orchestra · ") + pack->shortName, pack->licence, pack->notice, true });
        out.push_back ({ "engine:sfizz", juce::String::fromUTF8 ("Pulse Orchestra 엔진 (sfizz)"), "BSD-2", orchestra::engineNotice(), false });
        return out;
    }

    out.push_back ({ "builtin:" + b.id, b.name, b.licence, gplText (b), false });
    return out;
}

/** 이 곡(모든 트랙의 악기)에 쓰인 고지. 같은 것은 한 번만. */
inline std::vector<Item> forSession (Session& s)
{
    std::vector<Item> out;
    for (auto* t : s.tracks())
        if (auto* inst = s.instrumentOf (*t))
            for (auto& item : forPlugin (*inst))
                if (std::none_of (out.begin(), out.end(), [&] (const Item& i) { return i.key == item.key; }))
                    out.push_back (item);
    return out;
}

inline bool seen (const juce::String& key) { return settings::flag ("notice." + key); }
inline void markSeen (const juce::String& key) { settings::setFlag ("notice." + key, true); }

/** 내보내기 직전 한 줄: 샘플 라이브러리 이름들 ("VPO · VSCO 샘플이 쓰였어요"). 없으면 빈 문자열. */
inline juce::String sampleLine (const std::vector<Item>& items)
{
    juce::StringArray names;
    for (auto& i : items)
        if (i.sampleLibrary)
            names.add (i.title.fromLastOccurrenceOf (juce::String::fromUTF8 ("· "), false, false).trim());
    return names.isEmpty() ? juce::String() : names.joinIntoString (juce::String::fromUTF8 (" · ")) + juce::String::fromUTF8 (" 샘플이 쓰였어요");
}

inline juce::String fullText (const std::vector<Item>& items)
{
    juce::String t;
    for (auto& i : items)
    {
        if (t.isNotEmpty())
            t << "\n\n";
        t << "■ " << i.title << "  (" << i.licence << ")\n" << i.text;
    }
    return t;
}

/** 고지문 페이지 (시트 안, 스크롤). */
class NoticePage : public juce::Component, public ui::SheetContent
{
public:
    explicit NoticePage (const std::vector<Item>& items, const juce::String& lead = {})
    {
        text_.setMultiLine (true, true);
        text_.setReadOnly (true);
        text_.setCaretVisible (false);
        text_.setScrollbarsShown (true);
        text_.setFont (theme::font (theme::type::label));
        text_.setColour (juce::TextEditor::backgroundColourId, theme::surfaceLow);
        text_.setColour (juce::TextEditor::textColourId, theme::text);
        text_.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        text_.setText ((lead.isNotEmpty() ? lead + "\n\n" : juce::String()) + fullText (items), false);
        addAndMakeVisible (text_);
    }
    int preferredHeight (int) override { return 460; }
    void resized() override { text_.setBounds (getLocalBounds().reduced (theme::space::l, theme::space::s)); }
    juce::String text() const { return text_.getText(); }

private:
    juce::TextEditor text_;
};
}
