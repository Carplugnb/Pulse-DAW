// 트랙 화면의 메뉴: 리전 · 마커 · 코드 · 트랙 추가
#include "Motion.h"
#include "../engine/PerfLog.h"
#include "ArrangeView.h"
#include "../engine/VideoTrack.h"
#include "../engine/VoiceScore.h"
#include "Haptics.h"
#include "AppSettings.h"
#include "../plugins/BuiltIns.h"
#include "SampleDrag.h"
#include "SoundMenu.h"
#include "../engine/SampleLibrary.h"
#include "ArrangeInternal.h"

namespace pd
{

juce::PopupMenu colourMenu (juce::Colour current, bool allowFollow, std::function<void (juce::Colour)> pick)
{
    struct Swatch : juce::PopupMenu::CustomComponent
    {
        Swatch (juce::Colour c, juce::String n, bool on) : colour (c), name (std::move (n)), ticked (on) {}
        void getIdealSize (int& w, int& h) override { w = 180; h = 40; }
        void paint (juce::Graphics& g) override
        {
            if (isItemHighlighted())
                g.fillAll (theme::text.withAlpha (0.08f));
            auto r = getLocalBounds().reduced (12, 8);
            const auto dot = r.removeFromLeft (24).toFloat();
            if (colour.isTransparent())
            {
                g.setColour (theme::textDim);
                g.drawEllipse (dot.reduced (1.0f), 1.5f);
            }
            else
            {
                g.setColour (colour);
                g.fillEllipse (dot);
            }
            g.setColour (theme::text);
            g.setFont (theme::font (14.0f, ticked));
            g.drawText (name, r.withTrimmedLeft (10), juce::Justification::centredLeft, true);
        }
        juce::Colour colour;
        juce::String name;
        bool ticked;
    };

    static const char* const names[] = { "초록", "파랑", "노랑", "청록", "빨강", "보라", "주황", "분홍", "연두", "남색", "회색", "모래" };
    juce::PopupMenu m;
    if (allowFollow)
    {
        juce::PopupMenu::Item item;
        item.itemID = 999;
        item.customComponent = new Swatch (juce::Colour(), u8 ("트랙 색 따르기"), current.isTransparent());
        item.action = [pick] { pick (juce::Colour()); };
        m.addItem (std::move (item));
        m.addSeparator();
    }
    int i = 0;
    for (const auto c : Session::palette())
    {
        juce::PopupMenu::Item item;
        item.itemID = 1000 + i;
        item.customComponent = new Swatch (c, juce::String::fromUTF8 (names[i]), c == current);
        item.action = [pick, c] { pick (c); };
        m.addItem (std::move (item));
        ++i;
    }
    return m;
}

void ArrangeView::contextRequested (const PointerEvent& ev)
{
    // 오토메이션: 고른 점이 있으면 그 점들의 메뉴
    if (mode_ == Mode::automation && ! autoSelection_.empty() && ev.pos.y >= rulerHeight)
        if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), autoTrackId_)))
        {
            ++menusRequested_;
            juce::PopupMenu m;
            m.addSectionHeader (u8 ("고른 점 ") + juce::String ((int) autoSelection_.size()) + u8 ("개"));
            m.addItem (u8 ("계단으로"), autoSelection_.size() >= 2, false, [this, id = t->itemID]
            {
                if (auto* tr = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                {
                    auto* param = autoParamFor (*tr);
                    const auto points = session_.automationFor (param);
                    double lo = 1.0e12, hi = -1.0;
                    for (auto i : autoSelection_)
                        if (juce::isPositiveAndBelow (i, (int) points.size()))
                            lo = std::min (lo, points[(size_t) i].beat), hi = std::max (hi, points[(size_t) i].beat);
                    session_.makeAutomationSteppedFor (param, lo, hi);
                }
                autoSelection_.clear();
                ++editCount_;
                repaint();
            });
            m.addItem (u8 ("고르기 풀기"), [this] { autoSelection_.clear(); repaint(); });
            m.addSeparator();
            m.addItem (u8 ("고른 점 지우기"), [this, id = t->itemID]
            {
                if (auto* tr = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                    session_.removeAutomationPointsFor (autoParamFor (*tr), std::vector<int> (autoSelection_.begin(), autoSelection_.end()));
                autoSelection_.clear();
                ++editCount_;
                repaint();
            });
            ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this)
                                 .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
            return;
        }

    // 코드 트랙 줄을 길게: 코드 메뉴
    if (chordLaneVisible() && ev.pos.y >= rulerBand_ && ev.pos.y < rulerHeight)
    {
        ++menusRequested_;
        chordDragIndex_ = -1;
        drag_ = Drag::done;
        const auto index = ev.pos.x >= lanesLeft() ? chordAt (ev.pos) : -1;
        const auto events = session_.chordEvents();
        const auto beat = index >= 0 ? events[(size_t) index].beat : juce::jmax (0.0, std::floor (xToBeat (ev.pos.x) / snapGrid()) * snapGrid());
        showChordLaneMenu (index, ev.pos.x >= lanesLeft() ? beat : session_.floorToBar (juce::jmax (0.0, session_.positionBeats())), ev.pos);
        return;
    }

    // 눈금자를 길게: 마커 (있는 마커 위면 그 마커의 메뉴, 빈 곳이면 새 마커)
    if (ev.pos.y < rulerBand_ && ev.pos.x >= lanesLeft())
    {
        ++menusRequested_;
        showMarkerMenu (markerAt (ev.pos, ev.kind), ev.pos);
        return;
    }

    const auto hit = hitTest (ev.pos, ev.kind);
    juce::PopupMenu m;
    ++menusRequested_;

    if (hit.clip != nullptr)
    {
        const auto isMidi = dynamic_cast<te::MidiClip*> (hit.clip) != nullptr;
        // 합치기 후보: 여러 개를 골라 둔 채 그중 하나를 길게 누르면 그 트랙의 고른 리전 전부, 아니면 바로 오른쪽 리전
        std::vector<te::EditItemID> joinIds;
        {
            const auto selected = selectedClips();
            const auto inSelection = std::find (selected.begin(), selected.end(), hit.clip) != selected.end();
            if (inSelection && selected.size() >= 2)
            {
                for (auto* c : selected)
                    if (c->getTrack() == hit.clip->getTrack())
                        joinIds.push_back (c->itemID);
            }
            else
            {
                te::Clip* next = nullptr;
                const auto start = session_.clipStartBeat (*hit.clip);
                for (auto* c : hit.track->getClips())
                    if (c != hit.clip && session_.clipStartBeat (*c) > start
                        && (next == nullptr || session_.clipStartBeat (*c) < session_.clipStartBeat (*next)))
                        next = c;
                if (next != nullptr)
                    joinIds = { hit.clip->itemID, next->itemID };
            }
            if (joinIds.size() < 2)
                joinIds.clear();
        }
        session_.select (hit.track, hit.clip);
        const auto id = hit.clip->itemID;
        m.addSectionHeader (hit.clip->getName().isNotEmpty() ? hit.clip->getName() : u8 ("리전"));

        if (isMidi && session_.isSessionPlayer (*hit.clip))
            m.addItem (u8 ("플레이어 설정 - 스타일 · 복잡도 · 세기"), [this, id]
            {
                if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), id)))
                    if (onShowPlayer)
                        onShowPlayer (*c);
            });
        if (isMidi)
            m.addItem (u8 ("에디터에서 열기"), [this] { if (onOpenEditor) onOpenEditor(); });
        m.addItem (u8 ("복제"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.duplicateClip (*c);
        });
        m.addItem (u8 ("복사"), [this] { perform (Action::copy); });
        // 삭제는 메뉴 첫 화면에 (긴 메뉴 맨 아래에 있으면 스크롤해야 보였다)
        m.addItem (u8 ("삭제"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.deleteClip (*c);
        });
        {
            // 누른 자리에서 자르기 (격자에 맞춘다)
            const auto grid = snapGrid();
            const auto at = grid > 0.0 ? std::round (xToBeat (ev.pos.x) / grid) * grid : xToBeat (ev.pos.x);
            const auto start = session_.clipStartBeat (*hit.clip), end = start + session_.clipLengthBeats (*hit.clip);
            m.addItem (u8 ("누른 자리에서 자르기"), at > start + 1.0e-6 && at < end - 1.0e-6, false, [this, id, at]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                    if (session_.splitClip (*c, at) != nullptr)
                        ++editCount_;
                repaint();
            });
        }
        if (! joinIds.empty())
        {
            std::vector<te::Clip*> clips;
            for (const auto& j : joinIds)
                if (auto* c = te::findClipForID (session_.edit(), j))
                    clips.push_back (c);
            const auto reason = session_.canJoinClips (clips);
            const auto label = joinIds.size() > 2 || std::find (joinIds.begin(), joinIds.end(), id) == joinIds.end() || selectedClips().size() >= 2
                                   ? u8 ("고른 리전 합치기 (") + juce::String ((int) joinIds.size()) + u8 ("개)")
                                   : u8 ("오른쪽 리전과 합치기");
            m.addItem (reason.isEmpty() ? label : label + " - " + reason, reason.isEmpty(), false, [this, joinIds]
            {
                std::vector<te::Clip*> list;
                for (const auto& j : joinIds)
                    if (auto* c = te::findClipForID (session_.edit(), j))
                        list.push_back (c);
                extraSelection_.clear();
                if (session_.joinClips (list) != nullptr)
                {
                    ++editCount_;
                    if (session_.onAudioNotice)
                        session_.onAudioNotice (u8 ("리전 ") + juce::String ((int) list.size()) + u8 ("개를 하나로 합쳤어요"));
                }
                else if (session_.onAudioNotice)
                    session_.onAudioNotice (session_.lastImportError());
                repaint();
            });
        }
        if (! (isMidi && session_.isSessionPlayer (*hit.clip)))
            m.addItem (isMidi ? u8 ("리전 설정 - 세기 · 조옮김 · 딜레이 · 퀀타이즈") : u8 ("리전 설정 - 미세 조정 (센트)"), [this, id]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                    if (onShowRegionParams)
                        onShowRegionParams (*c);
            });
        // 오디오 리전: Stem Separator 는 위쪽에 (폰 · 탭에서 메뉴를 밀지 않고 보이게)
        if (dynamic_cast<te::AudioClipBase*> (hit.clip) != nullptr)
        {
            const auto busy = session_.stemSplitProgress() >= 0.0f;
            m.addItem (busy ? u8 ("Stem Separator - 다른 리전을 나누는 중") : u8 ("Stem Separator - 보컬 · 드럼 · 베이스 · 나머지로 나누기"),
                       ! busy && dynamic_cast<te::WaveAudioClip*> (hit.clip) != nullptr, false, [this, id]
            {
                if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                    if (onSplitStems)
                        onSplitStems (*c);
            });
            m.addItem (u8 ("빠르기(BPM) 찾기 · 맞추기"), [this, id]
            {
                if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                    if (onDetectTempo)
                        onDetectTempo (*c);
            });
        }
        m.addItem (u8 ("이 트랙의 빈틈 없애기 (뒤 리전을 당기기)"), [this, trackId = hit.track->itemID, from = session_.clipStartBeat (*hit.clip)]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
                if (session_.removeGaps (*t, from) > 0)
                    ++editCount_;
            repaint();
        });
        if (isMidi && ! session_.isSessionPlayer (*hit.clip))
            m.addItem (u8 ("음높이별로 나누기"), [this, id]
            {
                if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (session_.edit(), id)))
                {
                    const auto made = session_.separateByPitch (*c);
                    if (! made.empty())
                    {
                        ++editCount_;
                        if (session_.onAudioNotice)
                            session_.onAudioNotice (u8 ("음높이별로 리전 ") + juce::String ((int) made.size()) + u8 ("개로 나눴어요"));
                    }
                }
                repaint();
            });
        m.addItem (u8 ("이름 바꾸기…"), [this, id] { renameClip (id); });
        m.addItem (session_.isClipMuted (*hit.clip) ? u8 ("음소거 풀기") : u8 ("음소거"), [this, id]
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.setClipMuted (*c, ! session_.isClipMuted (*c));
            repaint();
        });
        if (const auto takes = session_.clipTakeCount (*hit.clip); takes >= 2)
        {
            juce::PopupMenu menu;
            const auto current = session_.clipTake (*hit.clip);
            for (int i = 0; i < takes; ++i)
                menu.addItem (u8 ("테이크 ") + juce::String (i + 1), true, i == current, [this, id, i]
                {
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        session_.setClipTake (*c, i);
                    repaint();
                });
            m.addSubMenu (u8 ("테이크 (") + juce::String (current + 1) + "/" + juce::String (takes) + ")", menu);
        }
        {
            juce::PopupMenu repeat;
            for (const auto n : { 1, 2, 3, 4, 8, 16 })
                repeat.addItem (juce::String (n) + u8 ("번"), [this, id, n]
                {
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        session_.repeatClip (*c, n);
                });
            m.addSubMenu (u8 ("반복"), repeat);
        }
        m.addSubMenu (u8 ("색"), colourMenu (session_.clipColour (*hit.clip), true, [this, id] (juce::Colour colour)
        {
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.setClipColour (*c, colour);
            repaint();
        }));
        // 오디오 리전: 노멀라이즈 · 뒤집기 · 음높이 · 속도 · 템포 따라가기 · 게인 (원본 파일은 그대로)
        if (auto* audio = dynamic_cast<te::AudioClipBase*> (hit.clip))
        {
            const auto withAudio = [this, id] (std::function<void (te::AudioClipBase&)> fn)
            {
                return [this, id, fn = std::move (fn)]
                {
                    if (auto* c = dynamic_cast<te::AudioClipBase*> (te::findClipForID (session_.edit(), id)))
                        fn (*c);
                    ++editCount_;
                    repaint();
                };
            };
            juce::PopupMenu edit;
            edit.addItem (u8 ("노멀라이즈 (가장 큰 소리를 -0.3 dB 로)"), withAudio ([this] (te::AudioClipBase& c)
            {
                if (! session_.normaliseClip (c) && session_.onAudioNotice)
                    session_.onAudioNotice (u8 ("소리가 없거나 파일을 읽지 못해서 노멀라이즈하지 못했어요"));
            }));
            edit.addItem (u8 ("뒤집기 (거꾸로 재생)"), true, audio->getIsReversed(),
                          withAudio ([this] (te::AudioClipBase& c) { session_.setClipReversed (c, ! c.getIsReversed()); }));
            edit.addItem (u8 ("템포 따라가기"), true, session_.clipFollowsTempo (*audio),
                          withAudio ([this] (te::AudioClipBase& c) { session_.setClipFollowsTempo (c, ! session_.clipFollowsTempo (c)); }));

            juce::PopupMenu pitch;
            const auto semis = juce::roundToInt (audio->getPitchChange());
            for (const auto step : { -12, -1, 1, 12 })
                pitch.addItem ((step > 0 ? "+" : "") + juce::String (step) + u8 (step == 12 || step == -12 ? " (옥타브)" : ""),
                               withAudio ([this, step] (te::AudioClipBase& c) { session_.setClipPitch (c, c.getPitchChange() + (float) step); }));
            pitch.addItem (u8 ("원래 음높이"), semis != 0, false, withAudio ([this] (te::AudioClipBase& c) { session_.setClipPitch (c, 0.0f); }));
            edit.addSubMenu (u8 ("음높이 (") + (semis > 0 ? "+" : "") + juce::String (semis) + ")", pitch);

            juce::PopupMenu speed;
            const auto now = session_.clipSpeed (*audio);
            const std::pair<double, const char*> speeds[] = { { 0.5, "반 속도 (길이 두 배)" }, { 0.75, "3/4 속도" }, { 1.0, "원래 속도" },
                                                               { 1.5, "1.5배 속도" }, { 2.0, "두 배 속도 (길이 절반)" } };
            for (auto [ratio, label] : speeds)
                speed.addItem (u8 (label), true, std::abs (now - ratio) < 1.0e-3,
                               withAudio ([this, ratio = ratio] (te::AudioClipBase& c) { session_.setClipSpeed (c, ratio); }));
            edit.addSubMenu (u8 ("속도 (음높이는 그대로)"), speed);

            juce::PopupMenu gain;
            const auto db = juce::roundToInt (audio->getGainDB());
            for (const auto g : { -12, -6, -3, 0, 3, 6, 12 })
                gain.addItem ((g > 0 ? "+" : "") + juce::String (g) + " dB", true, db == g,
                              withAudio ([this, g] (te::AudioClipBase& c)
                              {
                                  session_.undoManager().beginNewTransaction ("Region gain");
                                  c.setGainDB ((float) g);
                              }));
            edit.addSubMenu (u8 ("게인 (") + (db > 0 ? "+" : "") + juce::String (db) + " dB)", gain);
            m.addSubMenu (u8 ("오디오 편집"), edit);
        }
        // Loop Grid: 이 리전을 그 트랙의 칸(장면)에 넣는다
        {
            juce::PopupMenu cells;
            const auto columns = session_.liveLoopColumns();
            for (int scene = 0; scene < columns; ++scene)
            {
                const auto taken = session_.cellClip (*hit.track, scene) != nullptr;
                cells.addItem (juce::String::fromUTF8 ("장면 ") + juce::String (scene + 1) + (taken ? juce::String::fromUTF8 (" (바꾸기)") : juce::String()),
                               [this, id, scene]
                {
                    if (auto* c = te::findClipForID (session_.edit(), id))
                        if (auto* t = dynamic_cast<te::AudioTrack*> (c->getTrack()))
                            if (session_.copyToCell (*c, *t, scene) != nullptr && session_.onAudioNotice)
                                session_.onAudioNotice (u8 ("Loop Grid 장면 ") + juce::String (scene + 1) + u8 (" 칸에 넣었어요"));
                });
            }
            if (! session_.isStack (*hit.track))
                m.addSubMenu (u8 ("Loop Grid 칸에 넣기"), cells);
        }
        // Chord Finder: 리전의 코드를 찾아 코드 트랙에 적는다
        if (! session_.isStack (*hit.track))
            m.addItem (u8 ("코드 찾기 (코드 트랙에 적기)"), [this, id]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                {
                    const auto found = session_.detectChords (*c);
                    if (session_.onAudioNotice)
                        session_.onAudioNotice (found > 0 ? u8 ("코드 ") + juce::String (found) + u8 ("개를 코드 트랙에 적었어요")
                                                          : u8 ("이 리전에서는 코드를 찾지 못했어요"));
                }
                repaint();
            });
        // 그 자리에서 오디오로: 악기·이펙트까지 소리 그대로 오디오 리전으로 (CPU 를 아끼거나 오디오로 더 다듬을 때)
        if (! session_.isStack (*hit.track))
            m.addItem (u8 ("그 자리에서 오디오로 (바운스)"), [this, id]
            {
                if (auto* c = te::findClipForID (session_.edit(), id))
                {
                    if (session_.bounceInPlace (*c) != nullptr)
                    {
                        ++editCount_;
                        if (session_.onAudioNotice)
                            session_.onAudioNotice (u8 ("오디오로 만들어 아래 새 트랙에 놓았어요 (원래 리전은 음소거)"));
                    }
                    else if (session_.onAudioNotice)
                        session_.onAudioNotice (session_.lastImportError());
                }
                repaint();
            });
        if (isMidi)
            m.addItem (u8 ("MIDI 파일로 내보내기…"), [this] { if (onExportClipMidi) onExportClipMidi(); });
        if (isMidi && onScoreItems && voicescore::voiceOf (session_, *hit.track) != nullptr)
        {
            juce::PopupMenu song;
            onScoreItems (song, hit.track->itemID);
            m.addSubMenu (u8 ("이 트랙을 노래 파일로 (음과 가사)"), song);
        }
    }
    else if (hit.track != nullptr)
    {
        const auto trackId = hit.track->itemID;
        const auto start = session_.floorToBar (xToBeat (ev.pos.x));
        session_.select (hit.track, nullptr);

        if (! session_.isStack (*hit.track))
            m.addItem (u8 ("여기에 새 클립"), [this, trackId, start]
            {
                if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), trackId)))
                    session_.createClip (*t, start, session_.beatsPerBarAt (start));
            });
        m.addItem (u8 ("트랙 메뉴…"), [this, index = hit.trackIndex]
        {
            if (auto* h = headers_[index])
                h->showMenu();
        });
    }
    else
    {
        // 손가락으로 길게: + 단추와 같은 창, 마우스 오른쪽 단추: 그 자리의 메뉴
        if (ui::MenuRoute::routesToSheet())
            openAddTrack();
        else
            showAddTrackMenu();
        return;
    }

    ui::showMenu (m, juce::PopupMenu::Options()
                         .withTargetComponent (this)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (ev.pos.toInt()))));
}

void ArrangeView::promptMarkerName (int index)
{
    const auto all = session_.markers();
    if (! juce::isPositiveAndBelow (index, (int) all.size()))
        return;
    auto* w = new juce::AlertWindow (u8 ("마커 이름"), {}, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", all[(size_t) index].name);
    w->addButton (u8 ("확인"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (u8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, index] (int result)
    {
        if (result == 1)
        {
            session_.renameMarker (index, w->getTextEditorContents ("name"));
            repaint();
        }
    }), true);
}

void ArrangeView::showChordLaneMenu (int index, double beat, juce::Point<float> at)
{
    juce::PopupMenu m;
    const auto events = session_.chordEvents();
    if (juce::isPositiveAndBelow (index, (int) events.size()))
    {
        m.addSectionHeader (session_.chordName (events[(size_t) index].chord));
        m.addItem (u8 ("바꾸기…"), [this, beat, index] { if (onEditChord) onEditChord (beat, index); });
        m.addItem (u8 ("다음 마디에 복제"), [this, index]
        {
            const auto all = session_.chordEvents();
            if (juce::isPositiveAndBelow (index, (int) all.size()))
            {
                const auto next = session_.barStartBeat (session_.barIndexAt (all[(size_t) index].beat) + 1);
                session_.setChord (next, all[(size_t) index].chord);
            }
        });
        m.addItem (u8 ("지우기"), [this, index] { session_.removeChord (index); });
        m.addSeparator();
    }
    else
        m.addItem (u8 ("여기에 코드 넣기…"), [this, beat] { if (onEditChord) onEditChord (beat, -1); });

    // 자주 쓰는 코드 진행 (프로젝트 조로, 이 마디부터 마디마다)
    {
        juce::PopupMenu progressions;
        const auto minor = session_.keyIsMinor();
        const auto& all = chords::progressions (minor);
        for (size_t i = 0; i < all.size(); ++i)
        {
            const auto list = chords::chordsOf (all[i], session_.keyRoot());
            juce::StringArray names;
            for (const auto& c : list)
                names.add (session_.chordName (c));
            if (names.size() > 6)
                names.removeRange (6, names.size()), names.add (u8 ("…"));
            progressions.addItem (juce::String (all[i].name) + "   (" + names.joinIntoString (" ") + ")", [this, list, beat]
            {
                session_.addChordsPerBar (beat, list);
            });
        }
        m.addSubMenu (u8 ("코드 진행 넣기 (") + session_.keyName() + u8 (", 이 마디부터)"), progressions);
    }

    // 코드를 따라 연주하는 새 트랙 (Pulse Band 처럼 단순하게)
    juce::PopupMenu players;
    const std::tuple<Session::ChordStyle, const char*, const char*, const char*> styles[] = {
        { Session::ChordStyle::pad, "warmpad", "패드 - 코드를 길게", "코드 패드" },
        { Session::ChordStyle::rhythm, "tine", "리듬 - 8분음표로 코드를", "코드 리듬" },
        { Session::ChordStyle::arpeggio, "pluck", "아르페지오 - 16분음표로 한 음씩", "코드 아르페지오" },
        { Session::ChordStyle::bass, "finger", "베이스 - 박마다 근음", "코드 베이스" },
        { Session::ChordStyle::bassFifth, "finger", "베이스 - 근음 · 5도 · 옥타브", "코드 베이스 2" } };
    for (const auto& [style, sound, label, trackName] : styles)
        players.addItem (u8 (label), ! events.empty(), false, [this, style = style, sound = sound, trackName = trackName]
        {
            addTrackSoon (u8 (trackName), [this, style, sound, trackName]
            {
                session_.batch ("Chord player", [&]
                {
                    if (auto* t = session_.addSoundTrack (sound, u8 (trackName)))
                        session_.createClipFromChords (*t, style);
                });
            });
        });
    m.addSubMenu (u8 ("코드를 따라 연주하는 트랙 만들기"), players, ! events.empty());
    m.addItem (u8 ("코드 모두 지우기"), ! events.empty(), false, [this] { session_.clearChords (0.0, 1.0e9); });
    m.addSeparator();
    m.addItem (u8 ("코드 트랙 숨기기"), [this] { session_.setChordTrackShown (false); });
    haptics::tick();
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (at.toInt()))));
}

void ArrangeView::showMarkerMenu (int index, juce::Point<float> at)
{
    juce::PopupMenu m;
    if (index >= 0)
    {
        m.addSectionHeader (session_.markers()[(size_t) index].name);
        m.addItem (u8 ("이름 바꾸기"), [this, index] { promptMarkerName (index); });
        m.addItem (u8 ("재생 위치로 옮기기"), [this, index] { session_.moveMarker (index, session_.positionBeats()); repaint(); });
        m.addItem (u8 ("지우기"), [this, index] { session_.removeMarker (index); ++editCount_; repaint(); });
    }
    else
    {
        const auto beat = juce::jmax (0.0, session_.floorToBar (xToBeat (at.x)));
        m.addItem (u8 ("여기에 마커 추가"), [this, beat] { session_.addMarker (beat); ++editCount_; repaint(); });
        m.addItem (u8 ("재생 위치에 마커 추가"), [this] { session_.addMarker (session_.positionBeats()); ++editCount_; repaint(); });
        const auto has = ! session_.markers().empty();
        m.addItem (u8 ("이전 마커로"), has, false, [this] { session_.seekToMarker (-1); repaint(); });
        m.addItem (u8 ("다음 마커로"), has, false, [this] { session_.seekToMarker (1); repaint(); });
    }
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> ((int) at.x, (int) at.y, 2, 2))));
}

void ArrangeView::addSoundSoon (const juce::String& id, const juce::String& name)
{
    addTrackSoon (name, [this, id, name]
    {
        if (addTrackWithSound (session_, id, name) != nullptr && onSoundAdded)
            onSoundAdded();
    });
}

void ArrangeView::addAudioSoon()
{
    addTrackSoon ("Audio", [this] { session_.addAudioTrack(); });
}

/** Pulse Band 연주자의 트랙 이름과 메뉴 글. 트랙 이름은 짧게 (좁은 트랙 머리에서 "Ban…"으로만 보였다. 리전 이름에 Band 가 남는다) */
static const std::tuple<Session::PlayerKind, const char*, const char*> bandPlayers[] = {
    { Session::PlayerKind::drums, "Pulse Band 드러머 - 스타일 · 복잡도 · 필인으로 알아서 연주", "Drums" },
    { Session::PlayerKind::bass, "Pulse Band 베이스 - 코드 트랙을 따라 연주", "Bass" },
    { Session::PlayerKind::keys, "Pulse Band 건반 - 컴핑 · 패드 · 아르페지오", "Keys" } };

void ArrangeView::addBandSoon (std::vector<Session::PlayerKind> kinds)
{
    if (kinds.empty())
        return;
    const auto nameOf = [] (Session::PlayerKind kind)
    {
        for (const auto& [k, label, name] : bandPlayers)
            if (k == kind)
                return juce::String (name);
        return juce::String ("Band");
    };
    addTrackSoon (kinds.size() > 1 ? juce::String ("Pulse Band") : nameOf (kinds.front()), [this, kinds, nameOf]
    {
        te::MidiClip* made = nullptr;
        session_.batch ("Pulse Band", [&]
        {
            // 밴드를 통째로 넣는데 코드가 없으면, 그 조의 흔한 진행을 적어 둔다 (한 화음만 울리지 않게. 코드 트랙에서 바꾼다).
            // 연주가 들어갈 길이만큼: 루프가 켜져 있으면 그 마디들, 아니면 지금 자리부터 여덟 마디
            if (kinds.size() > 1 && session_.chordEvents().empty())
            {
                const auto looped = session_.loopEnabled() && session_.loopEndBeat() > session_.loopStartBeat() + 0.5;
                const auto from = session_.floorToBar (looped ? session_.loopStartBeat() : juce::jmax (0.0, session_.positionBeats()));
                const auto bars = looped ? (size_t) juce::jlimit (1, 64, juce::roundToInt ((session_.loopEndBeat() - from) / session_.beatsPerBarAt (from))) : (size_t) 8;
                const auto once = chords::chordsOf (chords::progressions (session_.keyIsMinor()).front(), session_.keyRoot());
                auto list = once;
                list.clear();
                for (size_t i = 0; i < bars && ! once.empty(); ++i)
                    list.push_back (once[i % once.size()]);
                session_.addChordsPerBar (from, list);
                session_.setChordTrackShown (true);
            }
            for (const auto kind : kinds)
            {
                auto* t = kind == Session::PlayerKind::drums ? session_.addBuiltInTrack ("drums")
                        : session_.addSoundTrack (kind == Session::PlayerKind::bass ? "finger" : "grand");
                if (t == nullptr)
                    continue;
                t->setName (nameOf (kind));
                Session::PlayerSettings settings;
                settings.kind = kind;
                auto* clip = session_.createSessionPlayer (*t, settings);
                made = made != nullptr ? made : clip;
            }
        });
        if (made == nullptr || ! onShowPlayer || kinds.size() > 1)
            return; // 밴드를 통째로 넣었으면 바로 재생해 들어 보면 된다 (설정은 리전 메뉴에)
        const auto id = made->itemID;
        // 트랙이 들어온 뒤 설정 화면을 연다
        juce::Timer::callAfterDelay (60, [safe = juce::Component::SafePointer<ArrangeView> (this), id]
        {
            if (safe != nullptr && safe->onShowPlayer)
                if (auto* c = dynamic_cast<te::MidiClip*> (te::findClipForID (safe->session_.edit(), id)))
                    safe->onShowPlayer (*c);
        });
    });
}

void ArrangeView::showBandMenu()
{
    using P = Session::PlayerKind;
    juce::PopupMenu m;
    m.addSectionHeader ("Pulse Band");
    m.addItem (u8 ("모두 한꺼번에 - 드러머 · 베이스 · 건반이 함께 연주"), [this] { addBandSoon ({ P::drums, P::bass, P::keys }); });
    m.addSeparator();
    for (const auto& [kind, label, trackName] : bandPlayers)
        m.addItem (u8 (label), [this, kind = kind] { addBandSoon ({ kind }); });
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (8, 4, 40, 1))));
}

void ArrangeView::showAddTrackMenu (bool extrasOnly)
{
    // 먼저 무엇을 만들지 (빈 MIDI 트랙 · 오디오 트랙 · 드럼), 고르는 것들은 그 아래 칸에.
    // 머리글은 하나만 둔다: 손가락으로 열면 아래쪽 세부 창이 되고 그 머리글이 창 제목이 된다
    juce::PopupMenu m;
    m.addSectionHeader (u8 ("트랙 추가"));
    const auto addSynths = [this] (juce::PopupMenu& to)
    {
        for (int i = 0; i < numPresets; ++i)
        {
            const auto p = (InstrumentPreset) i;
            to.addItem (presetName (p) + u8 (" - 내장 신스 (4OSC)"), [this, p]
            {
                addTrackSoon (presetName (p), [this, p] { session_.addInstrumentTrack (p); });
            });
        }
        to.addSeparator();
        for (auto& b : builtInPlugins())
            if (b.isInstrument && b.id != "sounds" && b.id != "drums")
                to.addItem (b.name + " - " + b.description, [this, id = b.id, name = b.name]
                {
                    addTrackSoon (name, [this, id] { session_.addBuiltInTrack (id); });
                });
    };

    if (extrasOnly)
        addSynths (m);
    else
    {
        m.addItem (u8 ("악기 트랙 - 피아노로 시작하고, 브라우저에서 소리를 골라요"), [this]
        {
            addTrackSoon (u8 ("피아노"), [this]
            {
                if (session_.addSoundTrack ("grand") != nullptr && onPickInstrument)
                    onPickInstrument();
            });
        });
        m.addItem (u8 ("오디오 트랙 - 마이크 · 인터페이스 녹음, 오디오 파일"), [this] { addAudioSoon(); });
        m.addItem (u8 ("드럼 트랙 - Pulse Drums 패드 16개"), [this]
        {
            addTrackSoon ("Drums", [this] { session_.addBuiltInTrack ("drums"); });
        });
        m.addSeparator();

        // Pulse Band: 사람처럼 연주하는 드러머 · 베이스 · 건반 (코드 트랙을 따른다). 찾기 쉽게 맨 위 단계에 바로 둔다
        for (const auto& [kind, label, trackName] : bandPlayers)
            m.addItem (u8 (label), [this, kind = kind] { addBandSoon ({ kind }); });
        m.addSeparator();

        // 악기를 골라서 만들기
        juce::PopupMenu instruments;
        addSoundItems (instruments, {}, [this] (const juce::String& id, const juce::String& name) { addSoundSoon (id, name); });
        instruments.addSeparator();
        addSynths (instruments);
        m.addSubMenu (u8 ("악기를 골라서 만들기"), instruments);

        // 파일에서: 종류를 고르게 하지 않는다 (파일을 보고 안다)
        m.addItem (u8 ("파일 가져오기… - 오디오 · 휴대폰 녹음 · 동영상 소리 · MIDI, 여러 개도"), [this] { if (onImportFiles) onImportFiles(); });
    }
    m.addSeparator();

    // 묶음 (트랙 스택): 고른 트랙을 새 묶음에 넣는다. 다른 트랙은 그 트랙 메뉴의 "묶음"에서 넣는다
    {
        auto* selected = session_.selectedTrack();
        const auto can = selected != nullptr && ! session_.isStack (*selected) && session_.stackOf (*selected) == nullptr;
        m.addItem (can ? u8 ("\"") + selected->getName() + u8 ("\" 트랙으로 새 묶음 - 여러 트랙을 한꺼번에 조절") : u8 ("고른 트랙으로 새 묶음"), can, false,
                   [this, id = selected != nullptr ? selected->itemID : te::EditItemID()]
        {
            if (auto* t = dynamic_cast<te::AudioTrack*> (te::findTrackForID (session_.edit(), id)))
                if (session_.createStack ({ t }) != nullptr)
                    ++editCount_;
        });
    }
    m.addItem (session_.chordTrackShown() ? u8 ("코드 트랙 숨기기") : u8 ("코드 트랙 보기 - 코드 진행을 적고 따라 연주"), [this]
    {
        session_.setChordTrackShown (! session_.chordTrackShown());
    });
    if (phonevideo::available())
        m.addItem (session_.video().has() ? u8 ("영상 창 열기") : u8 ("영상 보며 만들기… - 영상을 골라 창에 띄우고, 다 되면 그 영상에 입혀 내보내요"), [this] { if (onVideo) onVideo(); });
    ui::showMenu (m, juce::PopupMenu::Options().withTargetComponent (this).withStandardItemHeight (40)
                         .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (8, 4, 40, 1))));
}

void ArrangeView::renameClip (te::EditItemID id)
{
    auto* clip = te::findClipForID (session_.edit(), id);
    if (clip == nullptr)
        return;

    auto* w = new juce::AlertWindow (u8 ("클립 이름"), {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", clip->getName());
    w->addButton (u8 ("바꾸기"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (u8 ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int result)
    {
        if (result == 1)
            if (auto* c = te::findClipForID (session_.edit(), id))
                session_.setClipName (*c, w->getTextEditorContents ("name"));
        repaint();
    }), true);
}

} // namespace pd
