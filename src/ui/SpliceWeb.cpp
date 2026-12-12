// Splice 웹 화면: 안드로이드는 SpliceWeb.java가 만든 WebView를 JUCE AndroidViewComponent에 끼운다.
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "SpliceWeb.h"

namespace pd::splice
{
namespace
{
    juce::CriticalSection testLock;
    juce::StringArray testEvents;
}

void injectForTesting (const juce::String& event)
{
    const juce::ScopedLock sl (testLock);
    testEvents.add (event);
}

#if JUCE_ANDROID
namespace
{
    jclass webClass (JNIEnv* env)
    {
        static jclass cls = nullptr;
        if (cls == nullptr)
        {
            if (auto local = env->FindClass ("com/pocketdaw/app/SpliceWeb"))
            {
                cls = (jclass) env->NewGlobalRef (local);
                env->DeleteLocalRef (local);
            }
            if (env->ExceptionCheck())
                env->ExceptionClear();
        }
        return cls;
    }

    bool clearException (JNIEnv* env)
    {
        if (! env->ExceptionCheck())
            return false;
        env->ExceptionClear();
        return true;
    }
}

bool available() { return true; }

juce::String poll()
{
    {
        const juce::ScopedLock sl (testLock);
        if (! testEvents.isEmpty())
        {
            auto e = testEvents[0];
            testEvents.remove (0);
            return e;
        }
    }
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? webClass (env) : nullptr;
    if (cls == nullptr)
        return {};
    auto m = env->GetStaticMethodID (cls, "poll", "()Ljava/lang/String;");
    if (m == nullptr)
    {
        clearException (env);
        return {};
    }
    auto s = (jstring) env->CallStaticObjectMethod (cls, m);
    if (clearException (env) || s == nullptr)
        return {};
    auto result = juce::juceString (s);
    env->DeleteLocalRef (s);
    return result;
}

struct WebView::Impl
{
    juce::AndroidViewComponent host;
    juce::GlobalRef view;
    bool compact = false;

    void callVoid (const char* name, const char* sig, bool argument = false, bool hasArgument = false)
    {
        auto* env = juce::getEnv();
        auto cls = env != nullptr ? webClass (env) : nullptr;
        if (cls == nullptr || view.get() == nullptr)
            return;
        if (auto m = env->GetStaticMethodID (cls, name, sig))
        {
            if (hasArgument)
                env->CallStaticVoidMethod (cls, m, view.get(), (jboolean) argument);
            else
                env->CallStaticVoidMethod (cls, m, view.get());
        }
        clearException (env);
    }
};

WebView::WebView() : impl_ (std::make_unique<Impl>())
{
    addAndMakeVisible (impl_->host);
}

WebView::~WebView()
{
    impl_->host.setView (nullptr);
}

bool WebView::created() const { return impl_->view.get() != nullptr; }

void WebView::ensureCreated (const juce::File& folder)
{
    if (created())
        return;
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? webClass (env) : nullptr;
    if (cls == nullptr)
        return;
    auto m = env->GetStaticMethodID (cls, "create", "(Landroid/content/Context;Ljava/lang/String;Z)Landroid/webkit/WebView;");
    if (m == nullptr)
    {
        clearException (env);
        return;
    }
    auto path = juce::javaString (folder.getFullPathName());
    auto local = env->CallStaticObjectMethod (cls, m, juce::getAppContext().get(), path.get(), (jboolean) impl_->compact);
    if (clearException (env) || local == nullptr)
        return;
    impl_->view = juce::GlobalRef (juce::LocalRef<jobject> (local));
    impl_->host.setView (impl_->view.get());
    resized();
}

void WebView::setCompact (bool compact)
{
    impl_->compact = compact;
    impl_->callVoid ("setCompact", "(Landroid/webkit/WebView;Z)V", compact, true);
}

void WebView::goHome() { impl_->callVoid ("goHome", "(Landroid/webkit/WebView;)V"); }
void WebView::reload() { impl_->callVoid ("reload", "(Landroid/webkit/WebView;)V"); }

bool WebView::goBack()
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? webClass (env) : nullptr;
    if (cls == nullptr || ! created())
        return false;
    auto m = env->GetStaticMethodID (cls, "goBack", "(Landroid/webkit/WebView;)Z");
    const auto ok = m != nullptr && env->CallStaticBooleanMethod (cls, m, impl_->view.get());
    return ! clearException (env) && ok;
}

void WebView::resized() { impl_->host.setBounds (getLocalBounds()); }

#else

bool available() { return false; }

juce::String poll()
{
    const juce::ScopedLock sl (testLock);
    if (testEvents.isEmpty())
        return {};
    auto e = testEvents[0];
    testEvents.remove (0);
    return e;
}

struct WebView::Impl
{
};

WebView::WebView() : impl_ (std::make_unique<Impl>()) {}
WebView::~WebView() = default;
bool WebView::created() const { return false; }
void WebView::ensureCreated (const juce::File&) {}
void WebView::setCompact (bool) {}
void WebView::goHome() {}
bool WebView::goBack() { return false; }
void WebView::reload() {}
void WebView::resized() {}

#endif
}
