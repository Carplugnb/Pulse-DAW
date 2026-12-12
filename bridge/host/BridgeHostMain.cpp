/*  PocketDAWBridge: 플러그인을 PocketDAW 대신 띄우는 별도 프로세스.

    PocketDAWBridge --scan <플러그인 경로> --out <xml 파일>
        플러그인을 열어 보고 설명(PluginDescription)들을 xml로 적는다. 찾으면 0.

    PocketDAWBridge --connect <포트>
        127.0.0.1:<포트>의 PocketDAW에 붙어서 명령을 기다린다 (Protocol.h).
        DAW와 연결이 끊기면 스스로 끝난다.

    Windows용으로 빌드한 것(PocketDAWBridge.exe)은 Wine 위에서 돌고, 리눅스용은 리눅스 VST3를 띄운다. */

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstring>
#include <thread>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 #include <immintrin.h>
#endif

#include "../Protocol.h"

using namespace juce;

namespace
{

inline void cpuPause()
{
   #if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
    _mm_pause();
   #elif defined(__aarch64__)
    asm volatile ("yield");
   #endif
}

AudioPluginFormatManager& formats()
{
    static AudioPluginFormatManager manager;
    static const bool initialised = []
    {
       #if JUCE_PLUGINHOST_VST3
        manager.addFormat (std::make_unique<VST3PluginFormat>());
       #endif
       #if JUCE_PLUGINHOST_VST
        manager.addFormat (std::make_unique<VSTPluginFormat>()); // VST2 (.dll · .so), FST 헤더로
       #endif
       #if JUCE_PLUGINHOST_LV2
        manager.addFormat (std::make_unique<LV2PluginFormat>()); // LV2 (.lv2 묶음)
       #endif
        return true;
    }();
    ignoreUnused (initialised);
    return manager;
}

int runScan (const String& path, const File& out)
{
    OwnedArray<PluginDescription> found;
    for (auto* format : formats().getFormats())
        if (format->fileMightContainThisPluginType (path))
            format->findAllTypesForFile (found, path);

    XmlElement root ("PLUGINS");
    for (auto* d : found)
        root.addChildElement (d->createXml().release());

    out.replaceWithText (root.toString());
    return found.isEmpty() ? 2 : 0;
}

//==============================================================================
/** 공유 메모리의 위치 정보를 플러그인에 보여 준다. */
struct SharedPlayHead final : public AudioPlayHead
{
    Optional<PositionInfo> getPosition() const override
    {
        if (! valid)
            return {};
        return info;
    }

    PositionInfo info;
    bool valid = false;
};

class EditorWindow final : public DocumentWindow
{
public:
    EditorWindow (const String& name, AudioProcessorEditor* editor, std::function<void()> onCloseIn)
        : DocumentWindow (name, Colours::black, DocumentWindow::closeButton), onClose (std::move (onCloseIn))
    {
        setUsingNativeTitleBar (true);
        setContentOwned (editor, true);
        setResizable (editor->isResizable(), false);
        // 화면 정보가 아직 없을 수 있어서(가상 화면, Wine 등) 그때는 왼쪽 위에 둔다.
        if (Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr)
            centreWithSize (getWidth(), getHeight());
        else
            setTopLeftPosition (40, 40);
        setVisible (true);
        toFront (true);
    }

    void closeButtonPressed() override { onClose(); }

private:
    std::function<void()> onClose;
};

//==============================================================================
class Host final : public InterprocessConnection,
                   private AudioProcessorListener,
                   private Thread
{
public:
    Host() : InterprocessConnection (false, pdbridge::connectionMagic), Thread ("PocketDAW bridge audio") {}

    ~Host() override
    {
        stopAudio();
        editor.reset();
        disconnect();
        if (plugin != nullptr)
            plugin->removeListener (this);
        plugin.reset();
        shm.reset();
        masterReference.clear();
    }

    bool start (int port) { return connectToSocket ("127.0.0.1", port, 15000); }

private:
    //==========================================================================
    void connectionMade() override
    {
        ValueTree hello (pdbridge::msg::hello);
        hello.setProperty ("version", pdbridge::protocolVersion, nullptr);
        send (hello);
    }

    void connectionLost() override
    {
        MessageManager::callAsync ([] { JUCEApplicationBase::quit(); });
    }

    void messageReceived (const MemoryBlock& data) override
    {
        auto v = ValueTree::readFromData (data.getData(), data.getSize());
        MessageManager::callAsync ([safe = WeakReference<Host> (this), v]
        {
            if (auto* h = safe.get())
                h->handle (v);
        });
    }

    void send (const ValueTree& v)
    {
        MemoryOutputStream out;
        v.writeToStream (out);
        sendMessage (out.getMemoryBlock());
    }

    //==========================================================================
    /** POCKETDAW_BRIDGE_LOG=<파일> 이면 받은 명령을 적는다 (문제 찾기용). */
    static void log (const String& text)
    {
        static const File file (SystemStats::getEnvironmentVariable ("POCKETDAW_BRIDGE_LOG", {}));
        if (file != File())
            file.appendText (Time::getCurrentTime().toString (false, true, true, true) + " " + text + "\n");
    }

    void handle (const ValueTree& v)
    {
        using namespace pdbridge;
        log (v.getType().toString() + (v.hasProperty ("index") ? " " + v["index"].toString() : String()));
        ValueTree reply (msg::reply);
        reply.setProperty ("id", v["id"], nullptr);
        bool ok = true;
        String error;

        if (v.hasType (msg::load))
            ok = load (v, reply, error);
        else if (plugin == nullptr && ! v.hasType (msg::quit))
            ok = false, error = "plugin not loaded";
        else if (v.hasType (msg::prepare))
        {
            stopAudio();
            prepare ((double) v["sampleRate"], (int) v["blockSize"]);
            startAudio();
            reply.setProperty ("latency", plugin->getLatencySamples(), nullptr);
        }
        else if (v.hasType (msg::release))
        {
            stopAudio();
            plugin->releaseResources();
            prepared = false;
            startAudio();
        }
        else if (v.hasType (msg::getState))
        {
            MemoryBlock state;
            plugin->getStateInformation (state);
            reply.setProperty ("data", var (state), nullptr);
        }
        else if (v.hasType (msg::setState))
        {
            if (auto* block = v["data"].getBinaryData())
                plugin->setStateInformation (block->getData(), (int) block->getSize());
            reply.setProperty ("program", plugin->getCurrentProgram(), nullptr);
        }
        else if (v.hasType (msg::setProgram))
        {
            plugin->setCurrentProgram ((int) v["index"]);
            reply.setProperty ("program", plugin->getCurrentProgram(), nullptr);
        }
        else if (v.hasType (msg::paramText))
        {
            if (auto* p = plugin->getParameters()[(int) v["index"]])
                reply.setProperty ("text", p->getText ((float) v["value"], 64), nullptr);
        }
        else if (v.hasType (msg::textToValue))
        {
            if (auto* p = plugin->getParameters()[(int) v["index"]])
                reply.setProperty ("value", p->getValueForText (v["text"].toString()), nullptr);
        }
        else if (v.hasType (msg::showEditor))
            ok = showEditor (error);
        else if (v.hasType (msg::hideEditor))
            editor.reset();
        else if (v.hasType (msg::quit))
        {
            send (reply.setProperty ("ok", true, nullptr));
            JUCEApplicationBase::quit();
            return;
        }
        else
            ok = false, error = "unknown command " + v.getType().toString();

        reply.setProperty ("ok", ok, nullptr);
        if (error.isNotEmpty())
            reply.setProperty ("error", error, nullptr);
        send (reply);
    }

    bool load (const ValueTree& v, ValueTree& reply, String& error)
    {
        if (plugin != nullptr)
        {
            error = "already loaded";
            return false;
        }

        shm = std::make_unique<MemoryMappedFile> (File (v["shm"].toString()), MemoryMappedFile::readWrite, false);
        if (shm->getData() == nullptr || shm->getSize() < sizeof (pdbridge::SharedBlock) || shared().magic != pdbridge::sharedMagic)
        {
            error = "cannot map shared memory " + v["shm"].toString();
            shm.reset();
            return false;
        }

        auto xml = parseXML (v["description"].toString());
        PluginDescription desc;
        if (xml == nullptr || ! desc.loadFromXml (*xml))
        {
            error = "bad plugin description";
            return false;
        }

        const auto sampleRate = (double) v["sampleRate"];
        const auto blockSize = (int) v["blockSize"];
        // LV2: 앱은 묶음 경로를 넘긴다. 묶음을 읽어 들이고 그 안에서 이름(·ID)이 같은 것을 고른다
        if (desc.pluginFormatName == "LV2" && File::isAbsolutePath (desc.fileOrIdentifier))
        {
            OwnedArray<PluginDescription> inBundle;
            for (auto* format : formats().getFormats())
                if (format->getName() == "LV2")
                    format->findAllTypesForFile (inBundle, desc.fileOrIdentifier);
            const PluginDescription* pick = nullptr;
            for (auto* d : inBundle)
                if (pick == nullptr && d->name == desc.name && (desc.uniqueId == 0 || d->uniqueId == desc.uniqueId))
                    pick = d;
            if (pick == nullptr && ! inBundle.isEmpty())
                pick = inBundle.getFirst();
            if (pick == nullptr)
            {
                error = "no LV2 plugin in " + desc.fileOrIdentifier;
                return false;
            }
            desc = *pick;
        }
        plugin = formats().createPluginInstance (desc, sampleRate, blockSize, error);
        if (plugin == nullptr)
            return false;

        plugin->setPlayHead (&playHead);
        prepare (sampleRate, blockSize);
        plugin->addListener (this);
        startAudio();

        auto& p = *plugin;
        reply.setProperty ("name", p.getName(), nullptr);
        reply.setProperty ("numInputs", p.getTotalNumInputChannels(), nullptr);
        reply.setProperty ("numOutputs", p.getTotalNumOutputChannels(), nullptr);
        reply.setProperty ("acceptsMidi", p.acceptsMidi(), nullptr);
        reply.setProperty ("producesMidi", p.producesMidi(), nullptr);
        reply.setProperty ("latency", p.getLatencySamples(), nullptr);
        reply.setProperty ("tail", p.getTailLengthSeconds(), nullptr);
        reply.setProperty ("hasEditor", p.hasEditor(), nullptr);
        reply.setProperty ("program", p.getCurrentProgram(), nullptr);

        for (int i = 0; i < p.getNumPrograms(); ++i)
        {
            ValueTree prog ("PROGRAM");
            prog.setProperty ("name", p.getProgramName (i), nullptr);
            reply.appendChild (prog, nullptr);
        }

        const auto params = p.getParameters();
        for (int i = 0; i < params.size(); ++i)
        {
            auto* param = params[i];
            ValueTree info ("PARAM");
            info.setProperty ("name", param->getName (128), nullptr);
            info.setProperty ("label", param->getLabel(), nullptr);
            info.setProperty ("default", param->getDefaultValue(), nullptr);
            info.setProperty ("value", param->getValue(), nullptr);
            info.setProperty ("steps", param->getNumSteps(), nullptr);
            info.setProperty ("discrete", param->isDiscrete(), nullptr);
            info.setProperty ("boolean", param->isBoolean(), nullptr);
            info.setProperty ("automatable", param->isAutomatable(), nullptr);
            info.setProperty ("meta", param->isMetaParameter(), nullptr);
            info.setProperty ("inverted", param->isOrientationInverted(), nullptr);
            info.setProperty ("category", (int) param->getCategory(), nullptr);
            if (auto* hosted = dynamic_cast<HostedAudioProcessorParameter*> (param))
                info.setProperty ("id", hosted->getParameterID(), nullptr);
            if (param->isDiscrete() && param->getNumSteps() <= 128)
                info.setProperty ("values", param->getAllValueStrings().joinIntoString ("\n"), nullptr);
            reply.appendChild (info, nullptr);
        }

        return true;
    }

    void prepare (double sampleRate, int blockSize)
    {
        preparedRate = sampleRate > 0 ? sampleRate : 44100.0;
        preparedBlockSize = jlimit (16, pdbridge::maxBlockSize, blockSize > 0 ? blockSize : 512);

        // VST3는 켜져 있는 동안 블록 크기를 바꿀 수 없어서, 다시 준비할 때는 먼저 끈다.
        if (prepared)
            plugin->releaseResources();

        plugin->setRateAndBufferSizeDetails (preparedRate, preparedBlockSize);
        plugin->prepareToPlay (preparedRate, preparedBlockSize);
        prepared = true;
        log ("prepared " + String (preparedRate) + " / " + String (preparedBlockSize));
    }

    bool showEditor (String& error)
    {
        if (editor != nullptr)
        {
            editor->toFront (true);
            return true;
        }

        if (! plugin->hasEditor())
        {
            error = "no editor";
            return false;
        }

        auto* ed = plugin->createEditorAndMakeActive();
        if (ed == nullptr)
        {
            error = "editor failed";
            return false;
        }

        editor = std::make_unique<EditorWindow> (plugin->getName(), ed, [this]
        {
            MessageManager::callAsync ([safe = WeakReference<Host> (this)]
            {
                if (auto* h = safe.get())
                {
                    h->editor.reset();
                    h->send (ValueTree (pdbridge::msg::editorClosed));
                }
            });
        });
        return true;
    }

    //==========================================================================
    // 플러그인이 스스로 바꾼 것 (자체 화면, 프로그램 바꾸기 등) → DAW에 알림
    void audioProcessorParameterChanged (AudioProcessor*, int index, float value) override
    {
        ValueTree v (pdbridge::msg::paramChanged);
        v.setProperty ("index", index, nullptr);
        v.setProperty ("value", value, nullptr);
        send (v);
    }

    void audioProcessorChanged (AudioProcessor* p, const ChangeDetails&) override
    {
        ValueTree v (pdbridge::msg::infoChanged);
        v.setProperty ("latency", p->getLatencySamples(), nullptr);
        v.setProperty ("program", p->getCurrentProgram(), nullptr);
        send (v);
    }

    void audioProcessorParameterChangeGestureBegin (AudioProcessor*, int index) override { sendGesture (index, true); }
    void audioProcessorParameterChangeGestureEnd (AudioProcessor*, int index) override { sendGesture (index, false); }

    void sendGesture (int index, bool begin)
    {
        ValueTree v (pdbridge::msg::gesture);
        v.setProperty ("index", index, nullptr);
        v.setProperty ("begin", begin, nullptr);
        send (v);
    }

    //==========================================================================
    pdbridge::SharedBlock& shared() { return *static_cast<pdbridge::SharedBlock*> (shm->getData()); }

    void startAudio()
    {
        if (shm != nullptr && ! isThreadRunning())
            startRealtimeThread (RealtimeOptions{}.withPriority (10));
    }

    void stopAudio() { stopThread (2000); }

    void run() override
    {
        auto& s = shared();
        auto last = s.requestSeq.load (std::memory_order_acquire);
        s.responseSeq.store (last, std::memory_order_release);
        int idle = 0;

        while (! threadShouldExit())
        {
            const auto request = s.requestSeq.load (std::memory_order_acquire);
            if (request == last)
            {
                s.hostHeartbeat.fetch_add (1, std::memory_order_relaxed);
                // 바로 앞까지 블록이 오던 중이면 잠깐 돌며 기다리고, 오래 쉬면 CPU를 놓아준다.
                if (++idle < 2000)
                    cpuPause();
                else if (idle < 20000)
                    std::this_thread::yield();
                else
                    Thread::sleep (1);
                continue;
            }

            idle = 0;
            last = request;
            processOne (s);
            s.responseSeq.store (request, std::memory_order_release);
        }
    }

    void processOne (pdbridge::SharedBlock& s)
    {
        const ScopedNoDenormals noDenormals;
        auto& p = *plugin;
        const auto n = jlimit (0, pdbridge::maxBlockSize, s.numSamples);
        const auto numChannels = jmin (pdbridge::maxChannels, jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()));

        for (int c = jmax (0, s.numInputChannels); c < numChannels; ++c)
            FloatVectorOperations::clear (s.audio[c], n);

        midiIn.clear();
        for (int i = 0; i < jmin (s.numMidiIn, pdbridge::maxMidiEvents); ++i)
        {
            const auto& e = s.midiIn[i];
            if (e.size > 0 && e.size <= 3)
                midiIn.addEvent (e.data, e.size, jlimit (0, jmax (0, n - 1), (int) e.sampleOffset));
        }

        const auto params = p.getParameters();
        for (int i = 0; i < jmin (s.numParamChanges, pdbridge::maxParamChanges); ++i)
            if (auto* param = params[s.paramChanges[i].index])
                param->setValue (s.paramChanges[i].value);

        playHead.valid = s.hasPosition != 0;
        if (playHead.valid)
        {
            auto& info = playHead.info;
            info.setIsPlaying (s.isPlaying != 0);
            info.setIsLooping (s.isLooping != 0);
            info.setBpm (s.bpm);
            info.setPpqPosition (s.ppqPosition);
            info.setPpqPositionOfLastBarStart (s.ppqLastBarStart);
            info.setTimeInSeconds (s.timeInSeconds);
            info.setTimeInSamples (s.timeInSamples);
            info.setTimeSignature (AudioPlayHead::TimeSignature { s.timeSigNumerator, s.timeSigDenominator });
        }

        const auto nonRealtime = s.nonRealtime != 0;
        if (nonRealtime != p.isNonRealtime())
            p.setNonRealtime (nonRealtime);

        midi.clear();
        s.processed = prepared ? 1 : 0;

        // 플러그인에 준비시킨 블록 크기보다 크게 넘기면 안 되므로 잘라서 처리한다.
        for (int start = 0; start < n; start += preparedBlockSize)
        {
            const auto len = jmin (preparedBlockSize, n - start);
            float* channels[pdbridge::maxChannels] {};
            for (int c = 0; c < numChannels; ++c)
                channels[c] = s.audio[c] + start;

            AudioBuffer<float> buffer (channels, numChannels, len);
            chunkMidi.clear();
            chunkMidi.addEvents (midiIn, start, len, -start);

            if (prepared)
            {
                const ScopedLock sl (p.getCallbackLock());
                p.processBlock (buffer, chunkMidi);
                midi.addEvents (chunkMidi, 0, -1, start);
            }
            else
            {
                buffer.clear();
            }

            if (playHead.valid && s.isPlaying != 0)
            {
                // 다음 조각의 위치
                auto& info = playHead.info;
                const auto seconds = len / jmax (1.0, preparedRate);
                info.setTimeInSamples (*info.getTimeInSamples() + len);
                info.setTimeInSeconds (*info.getTimeInSeconds() + seconds);
                info.setPpqPosition (*info.getPpqPosition() + seconds * s.bpm / 60.0);
            }
        }

        int count = 0;
        for (const auto meta : midi)
        {
            if (count >= pdbridge::maxMidiEvents)
                break;
            if (meta.numBytes > 3)
                continue;
            auto& e = s.midiOut[count++];
            e.sampleOffset = meta.samplePosition;
            e.size = (std::uint8_t) meta.numBytes;
            std::memcpy (e.data, meta.data, (size_t) meta.numBytes);
        }
        s.numMidiOut = count;
    }

    std::unique_ptr<MemoryMappedFile> shm;
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<EditorWindow> editor;
    SharedPlayHead playHead;
    MidiBuffer midi, midiIn, chunkMidi;
    bool prepared = false;
    double preparedRate = 44100.0;
    int preparedBlockSize = 512;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Host)
};

//==============================================================================
class BridgeApp final : public JUCEApplication
{
public:
    const String getApplicationName() override { return "PocketDAWBridge"; }
    const String getApplicationVersion() override { return "0.5.0"; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise (const String&) override
    {
        SystemStats::setApplicationCrashHandler ([] (void*)
        {
            const File file (SystemStats::getEnvironmentVariable ("POCKETDAW_BRIDGE_LOG", {}));
            if (file != File())
                file.appendText ("CRASH\n" + SystemStats::getStackBacktrace() + "\n");
        });

        const auto args = getCommandLineParameterArray();
        const auto value = [&] (const char* name)
        {
            const auto i = args.indexOf (name);
            return i >= 0 && i + 1 < args.size() ? args[i + 1] : String();
        };

        if (args.contains ("--scan"))
        {
            setApplicationReturnValue (runScan (value ("--scan"), File (value ("--out"))));
            quit();
            return;
        }

        if (args.contains ("--connect"))
        {
            host = std::make_unique<Host>();
            if (! host->start (value ("--connect").getIntValue()))
            {
                setApplicationReturnValue (3);
                quit();
            }
            return;
        }

        std::cerr << "usage: PocketDAWBridge --scan <plugin> --out <file.xml> | --connect <port>" << std::endl;
        setApplicationReturnValue (1);
        quit();
    }

    void shutdown() override { host.reset(); }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const String&) override {}

private:
    std::unique_ptr<Host> host;
};

} // namespace

START_JUCE_APPLICATION (BridgeApp)
