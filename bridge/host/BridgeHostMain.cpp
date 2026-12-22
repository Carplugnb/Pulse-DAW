/*  PocketDAWBridge: 플러그인을 PocketDAW 대신 띄우는 별도 프로세스.

    PocketDAWBridge --scan <플러그인 경로> --out <xml 파일>
        플러그인을 열어 보고 설명(PluginDescription)들을 xml로 적는다. 찾으면 0.

    PocketDAWBridge --connect <포트>
        127.0.0.1:<포트>의 PocketDAW에 붙어서 명령을 기다린다 (Protocol.h).
        DAW와 연결이 끊기면 스스로 끝난다.

    PocketDAWBridge [--serve] [--port 47800] [--code 123456] [--folder <폴더>]… [--headless]
        PC 브리지 서버 (NetFrames.h): 같은 Wi-Fi의 폰이 이 PC의 플러그인(iLok 등 폰에서 못 도는 것 포함)을
        쓸 수 있게 한다. 창에 주소와 짝짓기 코드를 보여 준다.

    PocketDAWBridge --listen <포트> --token <t> --allow <목록 파일> --port-file <파일>
        서버가 플러그인마다 띄우는 호스트. 폰이 직접 붙는다 (제어 + 오디오 TCP).

    Windows용으로 빌드한 것(PocketDAWBridge.exe)은 Wine 위에서 돌고, 리눅스용은 리눅스 VST3를 띄운다. */

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <cstring>
#include <thread>
#include <chrono>
#include <iostream>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
 #include <immintrin.h>
#endif

#include "../Protocol.h"
#include "../NetFrames.h"
#include "../PresetFiles.h"
#include "RemoteScreen.h"

/** 작업 폴더를 플러그인 파일(또는 .vst3 묶음) 옆으로. 경로가 아니면(LV2 URI 등) 그대로 둔다. */
static void useFolderOf (const juce::String& fileOrIdentifier)
{
    if (! juce::File::isAbsolutePath (fileOrIdentifier))
        return;
    const juce::File f (fileOrIdentifier);
    const auto folder = f.isDirectory() && ! f.hasFileExtension ("vst3;lv2") ? f : f.getParentDirectory();
    if (folder.isDirectory())
        folder.setAsCurrentWorkingDirectory();
}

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
    useFolderOf (path); // 검사(인스턴스 생성)도 같은 이유로 플러그인 옆에서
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
/** DAW 안에 그림으로 보여 줄 플러그인 화면: 제목 없이 화면 왼쪽 위 (0, 0)에. 크기는 화면(Wine null: 1024 x 768) 안으로. */
class RemoteEditorWindow final : public Component, private ComponentListener
{
public:
    explicit RemoteEditorWindow (AudioProcessorEditor* ed) : editor (ed)
    {
        setOpaque (true);
        addAndMakeVisible (*editor);
        int sw = 0, sh = 0;
        remotescreen::screenSize (sw, sh);
        originalWidth = editor->getWidth();
        originalHeight = editor->getHeight();
        if (sw > 0 && sh > 0 && (originalWidth > sw || originalHeight > sh))
        {
            // 줄이기: 먼저 플러그인 배율(VST3 content scale), 안 되면 크기 바꾸기가 되는 화면은 크기로
            scale = jmin ((float) sw / (float) originalWidth, (float) sh / (float) originalHeight);
            editor->setScaleFactor (scale);
            if ((editor->getWidth() > sw || editor->getHeight() > sh) && editor->isResizable())
                editor->setSize (jmin (sw, roundToInt ((float) originalWidth * scale)), jmin (sh, roundToInt ((float) originalHeight * scale)));
        }
        editor->addComponentListener (this);
        setSize (jmax (1, editor->getWidth()), jmax (1, editor->getHeight()));
        setTopLeftPosition (0, 0);
        addToDesktop (0);
        setVisible (true);
        toFront (true);
    }

    ~RemoteEditorWindow() override
    {
        if (editor != nullptr)
            editor->removeComponentListener (this);
        removeFromDesktop();
        editor.reset();
    }

    void paint (Graphics& g) override { g.fillAll (Colours::black); }
    void* hwnd() const { return getWindowHandle(); }

    std::unique_ptr<AudioProcessorEditor> editor;
    int originalWidth = 0, originalHeight = 0;
    float scale = 1.0f;

private:
    void componentMovedOrResized (Component& c, bool, bool wasResized) override
    {
        if (wasResized && &c == editor.get())
            setSize (jmax (1, editor->getWidth()), jmax (1, editor->getHeight()));
    }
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
        audioServer.reset();
        audioLink.reset();
        controlServer.reset();
        editor.reset();
        remoteEditor.reset();
        disconnect();
        if (plugin != nullptr)
            plugin->removeListener (this);
        plugin.reset();
        shm.reset();
        masterReference.clear();
    }

    bool start (int port) { return connectToSocket ("127.0.0.1", port, 15000); }

    /** 같은 프로세스에 연결(플러그인)을 하나 더 만든다 / 이 연결이 끝났다 (BridgeApp 이 정한다). */
    std::function<bool (int port)> onSpawn;
    std::function<void (Host*)> onFinished;
    bool finished = false;

    void finish()
    {
        if (finished)
            return;
        finished = true;
        stopAudio();
        if (onFinished)
            MessageManager::callAsync ([cb = onFinished, self = this] { cb (self); });
        else
            JUCEApplicationBase::quit();
    }

    /** PC 브리지: 폰이 붙기를 기다린다. 토큰과 허용 목록(서버가 검사한 플러그인)을 확인한다. */
    bool listen (int port, const String& tokenIn, const File& allowFile, const File& portFile)
    {
        token = tokenIn;
        if (allowFile.existsAsFile())
            allowed.addLines (allowFile.loadFileAsString());
        allowed.removeEmptyStrings();
        listenMode = true;
        controlServer = std::make_unique<ControlServer> (*this);
        if (! controlServer->beginWaitingForSocket (port))
            return false;
        portFile.replaceWithText (String (controlServer->getBoundPort()));
        // 아무도 오지 않으면 끝낸다
        Timer::callAfterDelay (60000, [safe = WeakReference<Host> (this)]
        {
            if (auto* h = safe.get(); h != nullptr && ! h->isConnected())
                JUCEApplicationBase::quit();
        });
        return true;
    }

private:
    //==========================================================================
    // PC 브리지 (NetFrames.h)
    struct ControlServer : public InterprocessConnectionServer
    {
        explicit ControlServer (Host& h) : host (h) {}
        InterprocessConnection* createConnectionObject() override
        {
            if (taken)
                return nullptr; // 호스트 하나에 폰 하나
            taken = true;
            MessageManager::callAsync ([this] { stop(); });
            return &host;
        }
        Host& host;
        bool taken = false;
    };

    struct AudioLink : public InterprocessConnection
    {
        explicit AudioLink (Host& h) : InterprocessConnection (false, pdbridge::connectionMagic), host (h) {}
        ~AudioLink() override { disconnect(); }
        void connectionMade() override {}
        void connectionLost() override {}
        void messageReceived (const MemoryBlock& data) override
        {
            if (! authed)
            {
                authed = data.toString() == host.token;
                if (! authed)
                    MessageManager::callAsync ([safe = WeakReference<Host> (&host)] { if (auto* h = safe.get()) h->audioLink.reset(); });
                return;
            }
            std::uint32_t seq = 0;
            auto& s = *host.netBlock;
            if (! pdbridge::net::readRequest (data, seq, s))
                return;
            {
                const ScopedLock sl (host.processLock);
                host.processOne (s);
            }
            out.reset();
            pdbridge::net::writeResponse (out, seq, s, host.plugin != nullptr ? host.plugin->getTotalNumOutputChannels() : 0);
            sendMessage (out.getMemoryBlock());
        }
        Host& host;
        bool authed = false;
        MemoryOutputStream out;
    };

    struct AudioServer : public InterprocessConnectionServer
    {
        explicit AudioServer (Host& h) : host (h) {}
        InterprocessConnection* createConnectionObject() override
        {
            if (host.audioLink != nullptr)
                return nullptr;
            host.audioLink = std::make_unique<AudioLink> (host);
            return host.audioLink.get();
        }
        Host& host;
    };

    //==========================================================================
    void connectionMade() override
    {
        ValueTree hello (pdbridge::msg::hello);
        hello.setProperty ("version", pdbridge::protocolVersion, nullptr);
        send (hello);
    }

    void connectionLost() override
    {
        MessageManager::callAsync ([safe = WeakReference<Host> (this)]
        {
            if (auto* h = safe.get())
                h->finish();
        });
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
        if (! v.hasType (msg::editorFrame) && ! v.hasType (msg::editorInput) && ! v.hasType (msg::ping))
            log (v.getType().toString() + (v.hasProperty ("index") ? " " + v["index"].toString() : String()));
        ValueTree reply (msg::reply);
        reply.setProperty ("id", v["id"], nullptr);
        bool ok = true;
        String error;

        if (v.hasType (msg::ping))
        {
            if (const auto hold = jlimit (0, 20000, (int) v["hold"]); hold > 0)
                Thread::sleep (hold);
        }
        else if (v.hasType (msg::spawnSession))
        {
            ok = onSpawn != nullptr && onSpawn ((int) v["port"]);
            if (! ok)
                error = "cannot start another session";
        }
        else if (v.hasType (msg::load))
            ok = load (v, reply, error);
        else if (plugin == nullptr && ! v.hasType (msg::quit))
            ok = false, error = "plugin not loaded";
        else if (v.hasType (msg::prepare))
        {
            stopAudio();
            {
                const ScopedLock sl (processLock);
                prepare ((double) v["sampleRate"], (int) v["blockSize"]);
            }
            // DAW 가 한 블록 늦게 받아 쓰면(에뮬레이션 길) 블록 사이에 돌며 기다릴 까닭이 없다: 잠들어 기다린다.
            // Box64 · Wine 위에서 돌며 기다리면 큰 코어 하나를 계속 태워 기기가 뜨거워지고 앱이 느려졌다.
            relaxedWait = (bool) v.getProperty ("relaxed", false);
            startAudio();
            reply.setProperty ("latency", plugin->getLatencySamples(), nullptr);
        }
        else if (v.hasType (msg::release))
        {
            stopAudio();
            {
                const ScopedLock sl (processLock);
                plugin->releaseResources();
                prepared = false;
            }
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
        else if (v.hasType (msg::loadPreset))
        {
            if (auto* block = v["data"].getBinaryData())
                ok = pdbridge::presetfiles::load (*plugin, v["name"].toString(), *block);
            if (! ok)
                error = "this preset file does not fit the plug-in";
            reply.setProperty ("program", plugin->getCurrentProgram(), nullptr);
        }
        else if (v.hasType (msg::savePreset))
        {
            MemoryBlock data;
            const auto ext = pdbridge::presetfiles::save (*plugin, data);
            ok = ext.isNotEmpty();
            reply.setProperty ("ext", ext, nullptr);
            reply.setProperty ("data", var (data), nullptr);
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
        else if (v.hasType (msg::editorOpen))
            ok = openRemoteEditor (reply, error);
        else if (v.hasType (msg::editorFrame))
            ok = (bool) v["redrawOnly"] ? redrawRemoteEditor (error)
                                        : captureRemoteEditor ((bool) v["full"], (int) v.getProperty ("method", 1), reply, error);
        else if (v.hasType (msg::editorInput))
            ok = inputRemoteEditor (v, error);
        else if (v.hasType (msg::editorClose))
            remoteEditor.reset();
        else if (v.hasType (msg::quit))
        {
            send (reply.setProperty ("ok", true, nullptr));
            finish();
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

        const auto net = (bool) v["net"];
        if (listenMode && (! net || v["token"].toString() != token))
        {
            error = "not allowed";
            return false;
        }

        auto xml = parseXML (v["description"].toString());
        PluginDescription desc;
        if (xml == nullptr || ! desc.loadFromXml (*xml))
        {
            error = "bad plugin description";
            return false;
        }

        // PC 브리지: 서버가 검사한 플러그인만 (아무 파일이나 열게 하지 않는다)
        if (listenMode && ! allowed.contains (desc.fileOrIdentifier))
        {
            error = "plugin not in this PC's list";
            return false;
        }

        if (net)
        {
            netBlock = std::make_unique<pdbridge::SharedBlock>();
            std::memset ((void*) netBlock.get(), 0, sizeof (pdbridge::SharedBlock));
            audioServer = std::make_unique<AudioServer> (*this);
            if (! audioServer->beginWaitingForSocket (0))
            {
                error = "cannot open audio port";
                return false;
            }
            reply.setProperty ("audioPort", audioServer->getBoundPort(), nullptr);
        }
        else
        {
            shm = std::make_unique<MemoryMappedFile> (File (v["shm"].toString()), MemoryMappedFile::readWrite, false);
            if (shm->getData() == nullptr || shm->getSize() < sizeof (pdbridge::SharedBlock) || shared().magic != pdbridge::sharedMagic)
            {
                error = "cannot map shared memory " + v["shm"].toString();
                shm.reset();
                return false;
            }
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
        // 플러그인을 만들기 전에 작업 폴더를 플러그인 옆으로 (box64 + Wine에서는 시작 작업 폴더가 'unix\\home\\...'처럼 깨져,
        // Surge XT는 GetCurrentDirectoryW를 되풀이 부르다 스택이 넘쳐 죽었다)
        useFolderOf (desc.fileOrIdentifier);
        plugin = formats().createPluginInstance (desc, sampleRate, blockSize, error);
        if (plugin == nullptr)
            return false;

        plugin->setPlayHead (&playHead);
        prepare (sampleRate, blockSize);
        warmUp();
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
        reply.setProperty ("presetExts", pdbridge::presetfiles::extensionsFor (p).joinIntoString (";"), nullptr);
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

    /** 데우기: 에뮬레이션(Box64)은 처음 지나는 코드를 그때 번역하느라 첫 음에서 끊긴다. 올리자마자 소리 없이
        몇 음을 쳐서 소리 내는 길을 미리 번역해 둔다 (DynaCache 가 있으면 다음부터는 디스크에서 바로). 길어야 4초. */
    void warmUp()
    {
        if (SystemStats::getEnvironmentVariable ("PD_WARMUP", "0") != "1" || ! prepared)
            return;
        auto& p = *plugin;
        const auto start = Time::getMillisecondCounter();
        const auto n = preparedBlockSize;
        const auto numChannels = jmax (1, p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
        AudioBuffer<float> buffer (numChannels, n);
        MidiBuffer m;
        Random random (7);
        const bool instrument = p.acceptsMidi();
        int blocks = 0;
        for (; blocks < 160 && Time::getMillisecondCounter() - start < 4000; ++blocks)
        {
            buffer.clear();
            m.clear();
            if (instrument)
            {
                const int notes[] = { 36, 48, 55, 60, 64, 67, 72, 84 };
                if (blocks % 20 == 0)
                    for (auto note : notes)
                        m.addEvent (MidiMessage::noteOn (1, note, (uint8) (60 + (blocks % 3) * 30)), 0);
                if (blocks % 20 == 12)
                    for (auto note : notes)
                        m.addEvent (MidiMessage::noteOff (1, note), 0);
            }
            else
            {
                for (int c = 0; c < p.getTotalNumInputChannels(); ++c)
                    for (int i = 0; i < n; ++i)
                        buffer.setSample (c, i, (random.nextFloat() - 0.5f) * 0.2f);
            }
            const ScopedLock sl (p.getCallbackLock());
            p.processBlock (buffer, m);
        }
        buffer.clear();
        m.clear();
        for (int ch = 1; ch <= 16; ++ch)
            m.addEvent (MidiMessage::allNotesOff (ch), 0);
        {
            const ScopedLock sl (p.getCallbackLock());
            p.processBlock (buffer, m);
            p.reset();
        }
        log ("warm-up " + String (blocks) + " blocks in " + String (Time::getMillisecondCounter() - start) + " ms");
    }

    bool openRemoteEditor (ValueTree& reply, String& error)
    {
        if (remoteEditor == nullptr)
        {
            if (! plugin->hasEditor())
            {
                error = "no editor";
                return false;
            }
            editor.reset(); // 플러그인 화면은 하나만
            // Wine 화면: JUCE 8 플러그인이 그리기를 맞추는 VBlank 를 대신 만든다 (RemoteScreen.h).
            // 화면을 처음 열 때 한 번 (DXGI 를 띄우면 메모리를 먹으니 화면을 안 여는 플러그인에는 하지 않는다)
            static bool vblank = false;
            if (! vblank && SystemStats::getEnvironmentVariable ("PD_REMOTE_SCREEN", "1") != "0")
                vblank = remotescreen::enableSoftVBlank() || true;
            auto* ed = plugin->createEditorAndMakeActive();
            if (ed == nullptr)
            {
                error = "editor failed";
                return false;
            }
            remoteEditor = std::make_unique<RemoteEditorWindow> (ed);
        }
        if (remoteEditor->hwnd() == nullptr)
        {
            error = "no window";
            return false;
        }
        reply.setProperty ("width", remoteEditor->getWidth(), nullptr);
        reply.setProperty ("height", remoteEditor->getHeight(), nullptr);
        reply.setProperty ("scale", remoteEditor->scale, nullptr);
        reply.setProperty ("originalWidth", remoteEditor->originalWidth, nullptr);
        reply.setProperty ("originalHeight", remoteEditor->originalHeight, nullptr);
        reply.setProperty ("windows", String (remotescreen::describeWindows (remoteEditor->hwnd())), nullptr);
        // 앱 안 X 서버에 떴으면: 앱이 그 화면을 바로 보여 준다 (그림을 담아 보내지 않는다)
        if (const auto xid = remotescreen::wineX11Window (remoteEditor->hwnd()); xid != 0)
        {
            reply.setProperty ("x11", true, nullptr);
            reply.setProperty ("x11window", (int64) xid, nullptr);
            int sw = 0, sh = 0;
            remotescreen::screenSize (sw, sh);
            reply.setProperty ("screenWidth", sw, nullptr);
            reply.setProperty ("screenHeight", sh, nullptr);
        }
        return true;
    }

    /** 앱 안 X 서버로 보이는 화면: 창 전체를 다시 그리게만 한다 (그림은 X 서버로 바로 간다). */
    bool redrawRemoteEditor (String& error)
    {
        if (remoteEditor == nullptr)
        {
            error = "no editor";
            return false;
        }
        remotescreen::redraw (remoteEditor->hwnd());
        return true;
    }

    bool captureRemoteEditor (bool full, int method, ValueTree& reply, String& error)
    {
        if (remoteEditor == nullptr)
        {
            error = "no editor";
            return false;
        }
        // 우리 쪽 창(JUCE)은 미뤄 둔 다시 그리기를 바로 하게
        if (auto* peer = remoteEditor->getPeer())
            peer->performAnyPendingRepaintsNow();
        remotescreen::Frame f;
        if (! remotescreen::capture (remoteEditor->hwnd(), full, (remotescreen::Method) jlimit (0, 2, method), f))
        {
            error = "capture failed";
            return false;
        }
        reply.setProperty ("width", f.width, nullptr);
        reply.setProperty ("height", f.height, nullptr);
        reply.setProperty ("editorWidth", remoteEditor->getWidth(), nullptr);
        reply.setProperty ("editorHeight", remoteEditor->getHeight(), nullptr);
        reply.setProperty ("x", f.x, nullptr);
        reply.setProperty ("y", f.y, nullptr);
        reply.setProperty ("w", f.w, nullptr);
        reply.setProperty ("h", f.h, nullptr);
        if (f.w > 0)
            reply.setProperty ("data", var (MemoryBlock (f.bgra.data(), f.bgra.size())), nullptr);
        return true;
    }

    bool inputRemoteEditor (const ValueTree& v, String& error)
    {
        if (remoteEditor == nullptr)
        {
            error = "no editor";
            return false;
        }
        const auto text = v["text"].toString();
        std::u32string chars;
        for (auto t = text.getCharPointer(); ! t.isEmpty();)
            chars.push_back ((char32_t) t.getAndAdvance());
        if (! remotescreen::input (v["action"].toString().toStdString(), (int) v["x"], (int) v["y"], (int) v["delta"], chars, (int) v["key"]))
        {
            error = "input failed";
            return false;
        }
        return true;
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

        remoteEditor.reset();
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
        // 실시간 우선순위는 권한이 있어야 받는다 (root·rtkit). 안 되면 스레드가 아예 안 떠서
        // 소리가 안 나므로, 그때는 보통 스레드의 가장 높은 우선순위로 띄운다.
        if (shm != nullptr && ! isThreadRunning())
            if (! startRealtimeThread (RealtimeOptions{}.withPriority (10)))
                startThread (Priority::highest);
    }

    std::atomic<bool> relaxedWait { false };
    void stopAudio() { stopThread (2000); }

    void run() override
    {
        // 앱이 고른 빠른 코어에서만 (작은 코어로 옮겨지면 블록이 늦는다)
        remotescreen::pinCurrentThread ((unsigned long long) SystemStats::getEnvironmentVariable ("PD_AUDIO_CPUMASK", "0").getHexValue64());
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
                if (relaxedWait)
                {
                    if (++idle < 50)
                        cpuPause();
                    else
                        remotescreen::shortSleep();
                    continue;
                }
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
    // PC 브리지 (공유 메모리 대신)
    std::unique_ptr<pdbridge::SharedBlock> netBlock;
    std::unique_ptr<ControlServer> controlServer;
    std::unique_ptr<AudioServer> audioServer;
    std::unique_ptr<AudioLink> audioLink;
    CriticalSection processLock;
    String token;
    StringArray allowed;
    bool listenMode = false;
    std::unique_ptr<AudioPluginInstance> plugin;
    std::unique_ptr<EditorWindow> editor;
    std::unique_ptr<RemoteEditorWindow> remoteEditor;
    SharedPlayHead playHead;
    MidiBuffer midi, midiIn, chunkMidi;
    bool prepared = false;
    double preparedRate = 44100.0;
    int preparedBlockSize = 512;

    JUCE_DECLARE_WEAK_REFERENCEABLE (Host)
};

//==============================================================================
/** PC 브리지 서버 (--serve): 이 PC의 플러그인 목록을 폰에 주고, 폰이 고르면 플러그인마다 호스트(--listen)를 띄운다. */
class PcServer final : private InterprocessConnectionServer, private Timer
{
public:
    PcServer (int portIn, String codeIn, StringArray extraFolders, bool headless)
        : code (std::move (codeIn)), folders (std::move (extraFolders))
    {
        addDefaultFolders();
        ok = beginWaitingForSocket (portIn);
        port = getBoundPort();
        discovery.startThread();       // UDP 찾기 응답
        startScan();
        if (! headless)
            window = std::make_unique<StatusWindow> (*this);
        startTimer (1000);
        std::cout << "PocketDAWBridge server on port " << port << ", code " << code << std::endl;
    }

    ~PcServer() override
    {
        stopTimer();
        quitting = true;
        stop();
        if (scanThread.joinable())
            scanThread.join();
        discovery.stopThread (2000);
        connections.clear();
        children.clear();
    }

    bool isOk() const { return ok; }
    int getPort() const { return port; }

    String statusText() const
    {
        String s;
        Array<IPAddress> addresses;
        IPAddress::findAllAddresses (addresses);
        StringArray shown;
        for (auto& a : addresses)
            if (a != IPAddress::local())
                shown.add (a.toString());
        s << String::fromUTF8 ("PocketDAW 브리지 서버\n\n")
          << String::fromUTF8 ("주소: ") << shown.joinIntoString (", ") << "  ·  " << String::fromUTF8 ("포트 ") << port << "\n"
          << String::fromUTF8 ("짝짓기 코드: ") << code << "\n\n"
          << String::fromUTF8 ("플러그인 ") << getList().size() << String::fromUTF8 ("개") << (scanning.load() ? String::fromUTF8 (" (검사 중…)") : String()) << "\n"
          << String::fromUTF8 ("연결된 플러그인 ") << children.size() << "\n\n"
          << String::fromUTF8 ("폰의 PocketDAW: 설정 → PC 브리지에서 이 PC를 찾고 코드를 넣어요.");
        return s;
    }

private:
    //==========================================================================
    void addDefaultFolders()
    {
       #if JUCE_WINDOWS
        const auto pf = File::getSpecialLocation (File::globalApplicationsDirectory);
        for (auto* sub : { "Common Files/VST3", "VSTPlugins", "Steinberg/VstPlugins", "Common Files/VST2", "Common Files/Steinberg/VST2" })
            folders.add (pf.getChildFile (sub).getFullPathName());
       #elif JUCE_MAC
        for (auto* f : { "/Library/Audio/Plug-Ins/VST3", "~/Library/Audio/Plug-Ins/VST3", "/Library/Audio/Plug-Ins/VST", "~/Library/Audio/Plug-Ins/VST" })
            folders.add (File (f).getFullPathName());
       #else
        for (auto* f : { "~/.vst3", "/usr/lib/vst3", "/usr/local/lib/vst3", "~/.vst", "/usr/lib/vst", "/usr/local/lib/vst" })
            folders.add (File (f).getFullPathName());
       #endif
        folders.removeDuplicates (true);
    }

    static StringArray candidates (const File& folder)
    {
        StringArray out;
        if (folder.hasFileExtension ("vst3;dll;so;vst"))
        {
            out.add (folder.getFullPathName());
            return out;
        }
       #if JUCE_WINDOWS
        const String pattern = "*.vst3;*.dll";
       #elif JUCE_MAC
        const String pattern = "*.vst3;*.vst";
       #else
        const String pattern = "*.vst3;*.so";
       #endif
        for (const auto& e : RangedDirectoryIterator (folder, true, pattern, File::findFilesAndDirectories | File::ignoreHiddenFiles))
        {
            const auto f = e.getFile();
            const auto path = f.getFullPathName();
            // 묶음 안의 것은 묶음으로
            bool inside = false;
            for (auto p = f.getParentDirectory(); p.getFullPathName().length() > folder.getFullPathName().length(); p = p.getParentDirectory())
                if (p.hasFileExtension ("vst3;vst"))
                    inside = true;
            if (! inside && ! (f.isDirectory() && f.hasFileExtension ("dll;so")))
                out.add (path);
        }
        return out;
    }

    void startScan()
    {
        if (scanning.exchange (true))
            return;
        if (scanThread.joinable())
            scanThread.join();
        scanThread = std::thread ([this]
        {
            Array<PluginDescription> found;
            const auto self = File::getSpecialLocation (File::currentExecutableFile);
            for (const auto& folder : folders)
                for (const auto& path : candidates (File (folder)))
                {
                    if (quitting.load())
                        break;
                    // 플러그인이 검사 중 죽어도 서버는 살도록 따로 띄워 검사한다
                    const auto out = File::getSpecialLocation (File::tempDirectory).getNonexistentChildFile ("pdbridge-scan", ".xml");
                    ChildProcess child;
                    if (! child.start (StringArray { self.getFullPathName(), "--scan", path, "--out", out.getFullPathName() }, 0))
                        continue;
                    if (! child.waitForProcessToFinish (60000))
                        child.kill();
                    if (auto xml = parseXML (out))
                        for (auto* e : xml->getChildIterator())
                        {
                            PluginDescription d;
                            if (d.loadFromXml (*e))
                                found.add (d);
                        }
                    out.deleteFile();
                }
            {
                const ScopedLock sl (listLock);
                list = found;
            }
            scanning = false;
        });
    }

    Array<PluginDescription> getList() const
    {
        const ScopedLock sl (listLock);
        return list;
    }

    //==========================================================================
    struct Conn : public InterprocessConnection
    {
        explicit Conn (PcServer& s) : InterprocessConnection (true, pdbridge::connectionMagic), server (s) {}
        ~Conn() override { disconnect(); }
        void connectionMade() override {}
        void connectionLost() override
        {
            MessageManager::callAsync ([&srv = server, self = this] { srv.connections.removeObject (self); });
        }
        void messageReceived (const MemoryBlock& data) override
        {
            const auto v = ValueTree::readFromData (data.getData(), data.getSize());
            ValueTree reply (pdbridge::msg::reply);
            reply.setProperty ("id", v["id"], nullptr);
            bool ok = true;
            String error;
            namespace nm = pdbridge::net::msg;

            if (v.hasType (nm::hello))
            {
                authed = v["code"].toString().trim() == server.code;
                ok = authed;
                if (! ok)
                    error = "wrong code";
                reply.setProperty ("name", SystemStats::getComputerName(), nullptr);
                reply.setProperty ("os", SystemStats::getOperatingSystemName(), nullptr);
            }
            else if (! authed)
                ok = false, error = "pair first";
            else if (v.hasType (nm::list))
            {
                XmlElement root ("PLUGINS");
                for (const auto& d : server.getList())
                    root.addChildElement (d.createXml().release());
                reply.setProperty ("xml", root.toString(), nullptr);
                reply.setProperty ("scanning", server.scanning.load(), nullptr);
            }
            else if (v.hasType (nm::rescan))
                server.startScan();
            else if (v.hasType (nm::spawn))
            {
                const auto r = server.spawn();
                ok = r.first > 0;
                if (ok)
                {
                    reply.setProperty ("port", r.first, nullptr);
                    reply.setProperty ("token", r.second, nullptr);
                }
                else
                    error = "could not start a plug-in host";
            }
            else
                ok = false, error = "unknown command";

            reply.setProperty ("ok", ok, nullptr);
            if (error.isNotEmpty())
                reply.setProperty ("error", error, nullptr);
            MemoryOutputStream out;
            reply.writeToStream (out);
            sendMessage (out.getMemoryBlock());
        }
        PcServer& server;
        bool authed = false;
    };

    InterprocessConnection* createConnectionObject() override
    {
        auto* c = new Conn (*this);
        MessageManager::callAsync ([this, c] { connections.add (c); });
        return c;
    }

    /** 플러그인 하나를 맡을 호스트를 띄운다. (포트, 토큰) */
    std::pair<int, String> spawn()
    {
        const auto self = File::getSpecialLocation (File::currentExecutableFile);
        const auto tmp = File::getSpecialLocation (File::tempDirectory);
        const auto allowFile = tmp.getNonexistentChildFile ("pdbridge-allow", ".txt");
        const auto portFile = tmp.getNonexistentChildFile ("pdbridge-port", ".txt");
        StringArray ids;
        for (const auto& d : getList())
            ids.add (d.fileOrIdentifier);
        allowFile.replaceWithText (ids.joinIntoString ("\n"));
        const auto token = pdbridge::net::newToken();

        auto child = std::make_unique<ChildProcess>();
        if (! child->start (StringArray { self.getFullPathName(), "--listen", "0", "--token", token,
                                          "--allow", allowFile.getFullPathName(), "--port-file", portFile.getFullPathName() }, 0))
            return { 0, {} };

        int childPort = 0;
        for (int i = 0; i < 200 && childPort == 0; ++i)
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (50)); // MSVC: Thread는 private 기반이라 이름으로 못 부른다
            childPort = portFile.loadFileAsString().trim().getIntValue();
            if (! child->isRunning())
                break;
        }
        portFile.deleteFile();
        if (childPort <= 0)
            return { 0, {} };
        MessageManager::callAsync ([this, c = child.release()] { children.add (c); });
        return { childPort, token };
    }

    /** UDP 찾기: "POCKETDAW?" → "POCKETDAW!|이름|포트" */
    struct Discovery : public juce::Thread
    {
        explicit Discovery (PcServer& s) : juce::Thread ("PocketDAW bridge discovery"), server (s) {}
        void run() override { server.answerDiscovery (*this); }
        PcServer& server;
    };

    void answerDiscovery (juce::Thread& thread)
    {
        DatagramSocket socket (true);
        socket.setEnablePortReuse (true);
        if (! socket.bindToPort (pdbridge::net::discoveryPort))
            return;
        char buf[256];
        while (! thread.threadShouldExit())
        {
            if (socket.waitUntilReady (true, 300) <= 0)
                continue;
            String sender;
            int senderPort = 0;
            const auto n = socket.read (buf, (int) sizeof (buf) - 1, false, sender, senderPort);
            if (n <= 0)
                continue;
            buf[n] = 0;
            if (String (buf).startsWith (pdbridge::net::discoveryQuery))
            {
                const auto answer = String (pdbridge::net::discoveryAnswer) + "|" + SystemStats::getComputerName() + "|" + String (port);
                socket.write (sender, senderPort, answer.toRawUTF8(), (int) answer.getNumBytesAsUTF8());
            }
        }
    }

    void timerCallback() override
    {
        // 끝난 호스트 정리
        for (int i = children.size(); --i >= 0;)
            if (! children[i]->isRunning())
                children.remove (i);
        if (window != nullptr)
            window->update();
    }

    struct StatusWindow : public DocumentWindow
    {
        explicit StatusWindow (PcServer& s) : DocumentWindow ("PocketDAW Bridge", Colours::black, DocumentWindow::closeButton), server (s)
        {
            label.setJustificationType (Justification::topLeft);
            label.setFont (FontOptions (18.0f));
            label.setSize (560, 260);
            setContentNonOwned (&label, true);
            setUsingNativeTitleBar (true);
            centreWithSize (560, 260);
            update();
            setVisible (true);
        }
        void update() { label.setText (server.statusText(), dontSendNotification); }
        void closeButtonPressed() override { JUCEApplicationBase::quit(); }
        PcServer& server;
        Label label;
    };

    String code;
    StringArray folders;
    int port = 0;
    bool ok = false;
    std::atomic<bool> scanning { false }, quitting { false };
    std::thread scanThread;
    Discovery discovery { *this };
    CriticalSection listLock;
    Array<PluginDescription> list;
    OwnedArray<Conn> connections;
    OwnedArray<ChildProcess> children;
    std::unique_ptr<StatusWindow> window;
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
        // 시작하자마자 정상 작업 폴더로 (Wine이 넘겨준 작업 폴더가 깨져 있을 수 있다)
        File::getSpecialLocation (File::currentExecutableFile).getParentDirectory().setAsCurrentWorkingDirectory();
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

        // 인자 없이 켜면 (PC에서 두 번 눌러 열면) PC 브리지 서버
        if (args.contains ("--serve") || args.isEmpty())
        {
            StringArray extra;
            for (int i = 0; i + 1 < args.size(); ++i)
                if (args[i] == "--folder")
                    extra.add (File (args[i + 1]).getFullPathName());
            const auto p = args.contains ("--port") ? value ("--port").getIntValue() : pdbridge::net::defaultPort;
            const auto c = args.contains ("--code") ? value ("--code") : pdbridge::net::newPairingCode();
            server = std::make_unique<PcServer> (p, c, extra, args.contains ("--headless"));
            if (! server->isOk())
            {
                std::cerr << "cannot listen on port " << p << std::endl;
                setApplicationReturnValue (4);
                quit();
            }
            else if (args.contains ("--port-file"))
                File (value ("--port-file")).replaceWithText (String (server->getPort()));
            return;
        }

        if (args.contains ("--listen"))
        {
            host = std::make_unique<Host>();
            if (! host->listen (value ("--listen").getIntValue(), value ("--token"), File (value ("--allow")), File (value ("--port-file"))))
            {
                setApplicationReturnValue (3);
                quit();
            }
            return;
        }

        if (args.contains ("--connect"))
        {
            if (! addHost (value ("--connect").getIntValue()))
            {
                setApplicationReturnValue (3);
                quit();
            }
            return;
        }

        std::cerr << "usage: PocketDAWBridge --scan <plugin> --out <file.xml> | --connect <port> | --serve [--port n] [--code c] [--folder dir]... [--headless]" << std::endl;
        setApplicationReturnValue (1);
        quit();
    }

    void shutdown() override { hosts.clear(); host.reset(); server.reset(); }

    /** 앱에 붙는 연결 하나 = 플러그인 하나. 한 프로세스(Wine)에 여럿을 둘 수 있다. 모두 끝나면 프로세스도 끝난다. */
    bool addHost (int port)
    {
        auto h = std::make_unique<Host>();
        h->onSpawn = [this] (int p) { return addHost (p); };
        h->onFinished = [this] (Host* done)
        {
            for (int i = hosts.size(); --i >= 0;)
                if (hosts[i] == done)
                    hosts.remove (i);
            if (hosts.isEmpty())
                quit();
        };
        if (! h->start (port))
            return false;
        hosts.add (h.release());
        return true;
    }
    void systemRequestedQuit() override { quit(); }
    void anotherInstanceStarted (const String&) override {}

private:
    std::unique_ptr<Host> host;
    OwnedArray<Host> hosts;
    std::unique_ptr<PcServer> server;
};

} // namespace

START_JUCE_APPLICATION (BridgeApp)
