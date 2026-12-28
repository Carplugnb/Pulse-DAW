#include "Session.h"
#include "SessionInternal.h"

namespace pd
{

// 트랙 스택 (묶음): 구성원 트랙의 출력을 묶음 트랙으로 보내 소리를 한데 모은다.
//   묶음 트랙   : pdStack = true. 클립·악기 없이 볼륨·팬·이펙트·센드만 가진 보통의 오디오 트랙.
//   구성원 트랙 : pdStackParent = 묶음 트랙의 ID. 출력이 묶음 트랙으로 간다.
// 트랙 순서는 늘 "묶음 트랙, 그 구성원들…" 로 붙어 있게 한다. 묶음 안에 묶음은 넣지 않는다.
static const juce::Identifier stackId { "pdStack" }, stackParentId { "pdStackParent" }, stackFoldedId { "pdStackFolded" };

bool Session::isStack (const te::AudioTrack& t) const { return (bool) t.state.getProperty (stackId, false); }

te::AudioTrack* Session::stackOf (const te::AudioTrack& t) const
{
    if (! t.state.hasProperty (stackParentId))
        return nullptr;
    auto* stack = dynamic_cast<te::AudioTrack*> (te::findTrackForID (*edit_, te::EditItemID::fromProperty (t.state, stackParentId)));
    return stack != nullptr && stack != &t && isStack (*stack) ? stack : nullptr;
}

juce::Array<te::AudioTrack*> Session::stackMembers (const te::AudioTrack& stack) const
{
    juce::Array<te::AudioTrack*> members;
    for (auto* t : tracks())
        if (stackOf (*t) == &stack)
            members.add (t);
    return members;
}

bool Session::stackFolded (const te::AudioTrack& stack) const { return (bool) stack.state.getProperty (stackFoldedId, false); }

void Session::setStackFolded (te::AudioTrack& stack, bool folded)
{
    if (! isStack (stack) || folded == stackFolded (stack))
        return;
    // 화면 상태라 되돌리기 기록에는 남기지 않는다
    stack.state.setProperty (stackFoldedId, folded, nullptr);
    // 접어서 안 보이게 된 트랙을 고르고 있었으면 묶음 트랙을 고른다
    if (folded)
        if (auto* selected = selectedTrack(); selected != nullptr && stackOf (*selected) == &stack)
            select (&stack, nullptr);
    notifySelection();
}

juce::Array<te::AudioTrack*> Session::visibleTracks() const
{
    auto all = tracks();
    // 화면이 그릴 때마다 묻는 함수라서, 접힌 묶음이 없으면 (대부분의 경우) 더 따져 보지 않는다
    bool anyFolded = false;
    for (auto* t : all)
        anyFolded = anyFolded || (isStack (*t) && stackFolded (*t));
    if (! anyFolded)
        return all;

    for (int i = all.size(); --i >= 0;)
        if (auto* stack = stackOf (*all[i]); stack != nullptr && stackFolded (*stack))
            all.remove (i);
    return all;
}

/** 구성원의 출력을 묶음 트랙으로 (nullptr 이면 다시 마스터로). */
static void routeInto (te::AudioTrack& member, te::AudioTrack* stack)
{
    if (stack != nullptr)
        member.getOutput().setOutputToTrack (stack);
    else
        member.getOutput().setOutputToDefaultDevice (false);
}

void Session::tidyStackOrder (te::AudioTrack& stack)
{
    te::Track* preceding = &stack;
    for (auto* m : stackMembers (stack))
    {
        const auto all = tracks();
        const auto index = all.indexOf (m);
        if (index <= 0 || all[index - 1] != preceding)
            moveTrackAfter (*m, preceding);
        preceding = m;
    }
}

te::AudioTrack* Session::createStack (const juce::Array<te::AudioTrack*>& wanted, const juce::String& name)
{
    // 묶을 수 있는 트랙만: 이미 다른 묶음에 든 트랙·묶음 트랙 자체는 뺀다
    juce::Array<te::AudioTrack*> members;
    for (auto* t : tracks()) // 지금 트랙 순서대로
        if (wanted.contains (t) && ! isStack (*t) && stackOf (*t) == nullptr)
            members.add (t);
    if (members.isEmpty())
        return nullptr;

    const ScopedNotifyOnce once (*this);
    te::AudioTrack* result = nullptr;
    batch ("Create stack", [&]
    {
        // 첫 구성원 바로 위에 묶음 트랙을 만든다
        const auto all = tracks();
        const auto firstIndex = all.indexOf (members.getFirst());
        te::Track* preceding = firstIndex > 0 ? all[firstIndex - 1] : nullptr;
        // 바로 위 트랙이 다른 묶음의 구성원이면 그 묶음 한가운데가 되므로, 그럴 일은 없다 (구성원이 아닌 트랙만 묶는다)
        auto track = edit_->insertNewAudioTrack (te::TrackInsertPoint (nullptr, preceding), nullptr);
        if (track == nullptr)
            return;
        result = track.get();
        // 첫 구성원이 맨 위 트랙이면 새 트랙이 그 위에 왔는지 확인하고 아니면 올린다
        if (const auto now = tracks(); now.indexOf (result) != firstIndex)
            moveTrackAfter (*result, preceding);

        juce::StringArray taken;
        for (auto* t : all)
            taken.add (t->getName());
        result->setName (uniqueName (name.isNotEmpty() ? name : juce::String::fromUTF8 ("묶음"), taken));
        result->setColour (members.getFirst()->getColour());
        result->state.setProperty (stackId, true, &undoManager());

        for (auto* m : members)
        {
            if (isTrackFrozen (*m))
                setTrackFrozen (*m, false); // 얼린 채로는 소리가 묶음을 거치지 않는다
            m->state.setProperty (stackParentId, result->itemID.toVar(), &undoManager());
            routeInto (*m, result);
        }
        tidyStackOrder (*result);
        select (result, nullptr);
    });
    edit_->getTransport().ensureContextAllocated();
    notifySelection();
    return result;
}

bool Session::addToStack (te::AudioTrack& track, te::AudioTrack& stack)
{
    if (! isStack (stack) || isStack (track) || &track == &stack || stackOf (track) == &stack)
        return false;

    batch ("Add to stack", [&]
    {
        if (isTrackFrozen (track))
            setTrackFrozen (track, false);
        track.state.setProperty (stackParentId, stack.itemID.toVar(), &undoManager());
        routeInto (track, &stack);
        // 맨 아래 구성원 다음 자리로
        const auto members = stackMembers (stack);
        te::Track* preceding = &stack;
        for (auto* m : members)
            if (m != &track)
                preceding = m;
        moveTrackAfter (track, preceding);
    });
    notifySelection();
    return true;
}

void Session::removeFromStack (te::AudioTrack& track)
{
    auto* stack = stackOf (track);
    if (stack == nullptr)
        return;

    batch ("Remove from stack", [&]
    {
        // 묶음 덩어리 바로 아래로 빼낸다 (덩어리 한가운데에 남지 않게)
        const auto members = stackMembers (*stack);
        track.state.removeProperty (stackParentId, &undoManager());
        routeInto (track, nullptr);
        if (members.getLast() != &track)
            moveTrackAfter (track, members.getLast());
    });
    notifySelection();
}

void Session::dissolveStack (te::AudioTrack& stack)
{
    if (! isStack (stack))
        return;

    batch ("Dissolve stack", [&]
    {
        for (auto* m : stackMembers (stack))
        {
            m->state.removeProperty (stackParentId, &undoManager());
            routeInto (*m, nullptr);
        }
        const auto wasSelected = stack.itemID == selectedTrackId_;
        const auto all = tracks();
        const auto index = all.indexOf (&stack);
        auto* next = index + 1 < all.size() ? all[index + 1] : (index > 0 ? all[index - 1] : nullptr);
        edit_->deleteTrack (&stack);
        if (wasSelected)
        {
            selectedTrackId_ = next != nullptr ? next->itemID : te::EditItemID();
            selectedClipId_ = {};
            routeMidiInputsToSelectedTrack();
        }
    });
    notifySelection();
}

void Session::adoptCopiedTrack (te::AudioTrack& copy, te::AudioTrack* stack)
{
    // 복사한 상태에는 출력이 "track N" (그때의 트랙 번호) 으로 적혀 있어서 믿을 수 없다. 묶음 정보에 맞춰 다시 잡는다
    if (stack != nullptr)
        copy.state.setProperty (stackParentId, stack->itemID.toVar(), &undoManager());
    else
        copy.state.removeProperty (stackParentId, &undoManager());
    routeInto (copy, stack);
}

te::AudioTrack* Session::duplicateStack (te::AudioTrack& source)
{
    te::AudioTrack* result = nullptr;
    batch ("Duplicate stack", [&]
    {
        const auto members = stackMembers (source);
        juce::StringArray taken;
        for (auto* t : tracks())
            taken.add (t->getName());

        const auto copyAfter = [&] (te::AudioTrack& original, te::Track& preceding) -> te::AudioTrack*
        {
            auto n = original.state.createCopy();
            te::EditItemID::remapIDs (n, nullptr, *edit_);
            auto inserted = edit_->insertTrack (n, original.state.getParent(), preceding.state, nullptr);
            auto* copy = dynamic_cast<te::AudioTrack*> (inserted.get());
            if (copy != nullptr)
            {
                copy->setName (uniqueName (original.getName(), taken));
                taken.add (copy->getName());
            }
            return copy;
        };

        // 묶음 덩어리 바로 아래에 새 묶음 트랙, 그 밑에 구성원의 사본들
        result = copyAfter (source, members.isEmpty() ? (te::Track&) source : (te::Track&) *members.getLast());
        if (result == nullptr)
            return;
        result->state.removeProperty (stackFoldedId, nullptr);
        te::Track* preceding = result;
        for (auto* m : members)
            if (auto* copy = copyAfter (*m, *preceding))
            {
                adoptCopiedTrack (*copy, result);
                preceding = copy;
            }
        select (result, nullptr);
    });
    edit_->getTransport().ensureContextAllocated();
    notifySelection();
    return result;
}

void Session::repairStackRouting()
{
    if (edit_ == nullptr)
        return;

    // 출력 대상은 "track N" (몇 번째 트랙) 이름으로 저장된다. 되돌리기가 트랙 순서와 그 이름을 따로따로 되돌리는 사이에
    // 엉뚱한 트랙을 가리키게 될 수 있어서, 묶음 정보(ID)와 어긋난 출력은 조용히 바로잡는다 (되돌리기 기록에는 남기지 않는다).
    bool changed = false;
    for (auto* t : tracks())
    {
        auto* stack = stackOf (*t);
        auto* dest = t->getOutput().getDestinationTrack();
        auto device = t->state.getChildWithName (te::IDs::OUTPUTDEVICES).getChildWithName (te::IDs::DEVICE);
        const auto toNowhere = dest == nullptr && device[te::IDs::name].toString().startsWith ("track "); // 없어진 트랙으로 나간다
        if (! device.isValid() || (dest == stack && ! toNowhere))
            continue;
        // 엔진은 받는 트랙의 ID 를 이름보다 먼저 믿는다 (tools/patch_tracktion.sh 의 pulseOutputByID)
        if (stack != nullptr)
            device.setProperty ("pulseDest", stack->itemID.toVar(), nullptr);
        else
            device.removeProperty ("pulseDest", nullptr);
        // 묶음에 들지 않은 트랙이 다른 트랙으로 가고 있으면 (묶음을 풀다가 남은 것) 마스터로 돌린다
        device.setProperty (te::IDs::name,
                            stack != nullptr ? juce::String ("track ") + juce::String (stack->getAudioTrackNumber())
                                             : te::DeviceManager::getDefaultAudioOutDeviceName (false),
                            nullptr);
        changed = true;
    }

    if (changed)
        edit_->restartPlayback();
}

} // namespace pd
