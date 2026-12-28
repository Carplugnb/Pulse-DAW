#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "../engine/Session.h"
#include "../engine/Sounds.h"
#include "../plugins/drums/PulseDrums.h"
#include "../plugins/BuiltIns.h"
#include "../plugins/orchestra/OrchestraProcessor.h"
#include "../plugins/orchestra/OrchestraLibrary.h"
#include "../plugins/voice/PulseVoice.h"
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
    bool quiet = false;    // 앱에 든 소리: 곡에 붙는 조건이 없으니 처음 쓸 때 알리지 않는다 (내보내기 화면과 정보에는 있다)
};

inline juce::String gplText (const BuiltInPlugin& b)
{
    return b.name + juce::String::fromUTF8 (" — ") + b.manufacturer + juce::String::fromUTF8 (" · ") + b.licence + "\n"
         + juce::String::fromUTF8 ("이 악기로 만든 소리와 곡은 사용자의 것이에요 (라이선스는 프로그램 코드에만 걸려요). "
                                   "소스 코드는 Pulse 저장소의 third_party 폴더에 있고, 앱 정보의 오픈소스 목록에서 볼 수 있어요.");
}

/** 앱에 든 녹음으로 만든 곡에 붙는 조건. CC BY 는 녹음을 나눌 때 만든 이를 적으라는 라이선스인데, 그 녹음으로 만든 곡에도 적어야 하는지는 보는 이마다 다르다.
    적어 두면 어느 쪽이든 걱정이 없으므로 적을 말을 알려 준다 (docs/SOUNDS.md). */
inline juce::String songTerms (const juce::String& licence, const juce::String& credit)
{
    if (! licence.startsWith ("CC BY"))
        return juce::String::fromUTF8 ("이 소리로 만든 곡은 어떤 조건도 없이 내 것이에요.");
    return juce::String::fromUTF8 ("이 소리로 만든 곡은 내 것이에요. 곡을 공개할 때는 소개 글에 만든 이를 적어 두면 안전해요: ") + credit + " (" + licence + ")";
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

    // 앱에 든 녹음 (docs/SOUNDS.md)
    if (auto* s = soundsOf (&p))
    {
        const auto pack = s->pack();
        const auto recorded = pack != nullptr && pack->credit.isNotEmpty();
        out.push_back ({ "sounds:" + (recorded ? pack->id : juce::String ("synth")),
                         juce::String::fromUTF8 ("Pulse Sounds · ") + (recorded ? pack->name : juce::String::fromUTF8 ("신스 · 오르간")),
                         recorded ? pack->licence : b.licence,
                         (recorded ? juce::String::fromUTF8 ("녹음: ") + pack->credit + "\n" + pack->url + "\n" + juce::String::fromUTF8 ("골라서 다듬고 이어지게 만들어 줄였어요. ")
                                   : juce::String::fromUTF8 ("앱이 그 자리에서 만들어 내는 소리예요. "))
                             + songTerms (recorded ? pack->licence : juce::String(), recorded ? pack->credit : juce::String()),
                         false, true });
        return out;
    }
    if (const auto* drums = dynamic_cast<drums::PulseDrumsProcessor*> (&wrapped->inner()))
    {
        const auto studio = drums->kitId() == "studio"; // 이 킷만 CC BY 다
        const juce::String licence (studio ? "CC BY 4.0" : "CC0 1.0");
        out.push_back ({ studio ? "sounds:drums:studio" : "sounds:drums", b.name, licence,
                         juce::String::fromUTF8 ("녹음: Naked Drums (CC BY 4.0, Wilkinson Audio) · Big Rusty Drums (CC0, Karoryfer Samples) · Virtuosity Drums (CC0, Versilian Studios · Karoryfer Samples) · "
                                                 "body_percussion (CC0). 여러 마이크를 섞고 다듬어 줄였어요. ")
                             + songTerms (licence, juce::String::fromUTF8 ("Naked Drums — Wilkinson Audio")),
                         false, true });
        return out;
    }

    // 노래하는 목소리: 앱에 든 로봇은 조건이 없지만, 가져온 목소리에는 만든 이의 이용 규약이 있다
    if (const auto* singer = dynamic_cast<voice::PulseVoiceProcessor*> (&wrapped->inner()); singer != nullptr && singer->voiceFolder() != juce::File())
    {
        const auto bank = singer->bank();
        out.push_back ({ "voice:" + singer->voiceName(), juce::String::fromUTF8 ("Pulse Voice · ") + singer->voiceName(), juce::String::fromUTF8 ("목소리의 이용 규약"),
                         juce::String::fromUTF8 ("가져온 목소리로 만든 노래는 그 목소리를 만든 이의 이용 규약(이름 적기 · 돈 받고 팔기 · 캐릭터 쓰기)을 따라야 해요.")
                             + (bank != nullptr && bank->note().isNotEmpty() ? "\n\n" + bank->note() : juce::String()),
                         true });
        return out;
    }
    if (b.id.startsWith ("pulse-"))
    {
        out.push_back ({ "builtin:" + b.id, b.name, b.licence, juce::String::fromUTF8 ("Pulse 가 직접 만든 악기예요. 이 소리로 만든 곡은 어떤 조건도 없이 내 것이에요."), false, true });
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
