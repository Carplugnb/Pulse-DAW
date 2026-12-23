// Wine 플러그인 화면용 X 서버: 안드로이드는 WinScreen.java (Winlator X 서버 · Vortek) 를 JNI 로 부른다.
#define JUCE_CORE_INCLUDE_JNI_HELPERS 1
#include <juce_core/juce_core.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include "WinScreen.h"
#include <unordered_map>

namespace pd::winscreen
{
bool mostlyOneColour (const std::uint32_t* pixels, int width, int height)
{
    if (pixels == nullptr || width <= 0 || height <= 0)
        return false;
    // 듬성듬성 세어도 충분하다: 가장 많은 색이 98.5% 를 넘으면 빈 화면 (포인터 화살표는 1% 도 안 된다)
    const auto step = juce::jlimit (1, 5, juce::jmin (width, height) / 60);
    std::unordered_map<std::uint32_t, int> counts;
    int total = 0, most = 0;
    for (int y = 0; y < height; y += step)
        for (int x = 0; x < width; x += step)
        {
            most = juce::jmax (most, ++counts[pixels[(size_t) y * (size_t) width + (size_t) x] & 0xffffffu]);
            ++total;
        }
    return (double) most > 0.985 * total;
}

#if JUCE_ANDROID
namespace
{
    jclass screenClass (JNIEnv* env)
    {
        static jclass cls = nullptr;
        if (cls == nullptr)
        {
            if (auto local = env->FindClass ("com/pocketdaw/app/WinScreen"))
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

    bool callBool (const char* name)
    {
        auto* env = juce::getEnv();
        auto cls = env != nullptr ? screenClass (env) : nullptr;
        if (cls == nullptr)
            return false;
        auto m = env->GetStaticMethodID (cls, name, "()Z");
        const bool r = m != nullptr && env->CallStaticBooleanMethod (cls, m);
        return ! clearException (env) && r;
    }

    juce::String lastError (JNIEnv* env, jclass cls)
    {
        auto m = env->GetStaticMethodID (cls, "lastError", "()Ljava/lang/String;");
        if (m == nullptr)
        {
            clearException (env);
            return {};
        }
        auto s = (jstring) env->CallStaticObjectMethod (cls, m);
        if (clearException (env) || s == nullptr)
            return {};
        auto r = juce::juceString (s);
        env->DeleteLocalRef (s);
        return r;
    }

    /** X 화면 크기: 플러그인 창 (보통 1000 × 700 안팎) 이 줄지 않고 들어가는 크기. 창 그림은 창 크기만큼만 만든다. */
    constexpr int screenW = 1600, screenH = 1000;

    std::atomic<View*> owner { nullptr };
}

bool available()
{
    auto* env = juce::getEnv();
    return env != nullptr && screenClass (env) != nullptr;
}

bool start (juce::String& error)
{
    static std::mutex m;
    const std::lock_guard<std::mutex> lock (m);
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr)
    {
        error = "WinScreen class missing";
        return false;
    }
    auto mid = env->GetStaticMethodID (cls, "start", "(Landroid/content/Context;III)Z");
    if (mid == nullptr)
    {
        clearException (env);
        error = "WinScreen.start missing";
        return false;
    }
    const bool ok = env->CallStaticBooleanMethod (cls, mid, juce::getAppContext().get(), (jint) displayNumber, (jint) screenW, (jint) screenH);
    if (clearException (env) || ! ok)
    {
        error = lastError (env, cls);
        if (error.isEmpty())
            error = "X server did not start";
        return false;
    }
    error = lastError (env, cls); // Vortek 만 실패했으면 여기 남는다
    return true;
}

bool running() { return callBool ("running"); }
bool hasVulkan() { return callBool ("hasVulkan"); }

int mappedWindows()
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr)
        return 0;
    auto m = env->GetStaticMethodID (cls, "mappedWindowCount", "()I");
    const int n = m != nullptr ? env->CallStaticIntMethod (cls, m) : 0;
    return clearException (env) ? 0 : n;
}

bool openLink (const juce::String& address)
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr)
        return false;
    auto m = env->GetStaticMethodID (cls, "openLink", "(Landroid/content/Context;Ljava/lang/String;)Z");
    const bool ok = m != nullptr && env->CallStaticBooleanMethod (cls, m, juce::getAppContext().get(), juce::javaString (address).get());
    return ! clearException (env) && ok;
}

struct View::Impl
{
    juce::AndroidViewComponent host;
    juce::GlobalRef view;
    int contentW = 0, contentH = 0;

    void callStatic (const char* name, const char* sig, jint a, jint b, bool twoArgs)
    {
        auto* env = juce::getEnv();
        auto cls = env != nullptr ? screenClass (env) : nullptr;
        if (cls == nullptr || view.get() == nullptr)
            return;
        if (auto m = env->GetStaticMethodID (cls, name, sig))
        {
            if (twoArgs)
                env->CallStaticVoidMethod (cls, m, view.get(), a, b);
            else
                env->CallStaticVoidMethod (cls, m, view.get(), (jboolean) (a != 0));
        }
        clearException (env);
    }

    std::array<float, 3> currentView() const; // 배율, 가운데 x · y

    /** 화면 픽셀: [너비, 높이, 픽셀…] (GL 이라 아래에서 위로). 못 읽으면 비어 있다. */
    std::vector<jint> readPixels (int timeoutMs)
    {
        auto* env = juce::getEnv();
        auto cls = env != nullptr ? screenClass (env) : nullptr;
        if (cls == nullptr || view.get() == nullptr)
            return {};
        auto m = env->GetStaticMethodID (cls, "capture", "(Landroid/view/View;I)[I");
        if (m == nullptr)
        {
            clearException (env);
            return {};
        }
        auto arr = (jintArray) env->CallStaticObjectMethod (cls, m, view.get(), (jint) timeoutMs);
        if (clearException (env) || arr == nullptr)
            return {};
        std::vector<jint> data ((size_t) env->GetArrayLength (arr));
        env->GetIntArrayRegion (arr, 0, (jsize) data.size(), data.data());
        env->DeleteLocalRef (arr);
        if (data.size() <= 2 || data[0] <= 0 || data[1] <= 0 || (juce::int64) data[0] * data[1] + 2 > (juce::int64) data.size())
            return {};
        return data;
    }

    void setActive (bool active) { callStatic ("setActive", "(Landroid/view/View;Z)V", active ? 1 : 0, 0, false); }
};

View::View() : impl_ (std::make_unique<Impl>())
{
    addAndMakeVisible (impl_->host);
}

View::~View()
{
    if (owner.load() == this)
    {
        impl_->setActive (false);
        owner = nullptr;
    }
    impl_->host.setView (nullptr);
}

bool View::attached() const { return impl_->host.getView() != nullptr; }

bool View::attach()
{
    JUCE_ASSERT_MESSAGE_THREAD
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr)
        return false;
    auto m = env->GetStaticMethodID (cls, "view", "(Landroid/content/Context;)Landroid/view/View;");
    if (m == nullptr)
    {
        clearException (env);
        return false;
    }
    auto local = env->CallStaticObjectMethod (cls, m, juce::getAppContext().get());
    if (clearException (env) || local == nullptr)
        return false;
    impl_->view = juce::GlobalRef (juce::LocalRef<jobject> (local));
    // 화면은 하나: 앞서 붙은 칸에서 떼어 온다
    if (auto* previous = owner.exchange (this); previous != nullptr && previous != this)
        previous->impl_->host.setView (nullptr);
    impl_->host.setView (impl_->view.get());
    setView (1.0f, { 0.5f, 0.5f }); // 앞의 플러그인에서 키운 채로 넘어오지 않게
    setMoveTool (false);
    impl_->setActive (isShowing());
    if (impl_->contentW > 0)
        setContentSize (impl_->contentW, impl_->contentH);
    resized();
    return true;
}

void View::setContentSize (int w, int h)
{
    impl_->contentW = w;
    impl_->contentH = h;
    impl_->callStatic ("setContentRegion", "(Landroid/view/View;II)V", w, h, true);
}

void View::setView (float z, juce::Point<float> centre)
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr || impl_->view.get() == nullptr)
        return;
    if (auto m = env->GetStaticMethodID (cls, "setView", "(Landroid/view/View;FFF)V"))
        env->CallStaticVoidMethod (cls, m, impl_->view.get(), (jfloat) z, (jfloat) centre.x, (jfloat) centre.y);
    clearException (env);
}

std::array<float, 3> View::Impl::currentView() const
{
    std::array<float, 3> r { 1.0f, 0.5f, 0.5f };
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr || view.get() == nullptr)
        return r;
    auto m = env->GetStaticMethodID (cls, "view", "(Landroid/view/View;)[F");
    auto arr = m != nullptr ? (jfloatArray) env->CallStaticObjectMethod (cls, m, view.get()) : nullptr;
    if (clearException (env) || arr == nullptr)
        return r;
    env->GetFloatArrayRegion (arr, 0, 3, r.data());
    env->DeleteLocalRef (arr);
    return r;
}

float View::zoom() const { return impl_->currentView()[0]; }

juce::Point<float> View::centre() const
{
    const auto v = impl_->currentView();
    return { v[1], v[2] };
}

void View::setMoveTool (bool on) { impl_->callStatic ("setMoveTool", "(Landroid/view/View;Z)V", on ? 1 : 0, 0, false); }

std::vector<int> View::touchForTest (juce::Point<float> at, float spread)
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr || impl_->view.get() == nullptr)
        return {};
    auto m = env->GetStaticMethodID (cls, "touchForTest", "(Landroid/view/View;FFF)[I");
    auto arr = m != nullptr ? (jintArray) env->CallStaticObjectMethod (cls, m, impl_->view.get(), (jfloat) at.x, (jfloat) at.y, (jfloat) spread) : nullptr;
    if (clearException (env) || arr == nullptr)
        return {};
    std::vector<int> r ((size_t) env->GetArrayLength (arr));
    env->GetIntArrayRegion (arr, 0, (jsize) r.size(), r.data());
    env->DeleteLocalRef (arr);
    return r;
}

juce::Image View::capture (int timeoutMs)
{
    const auto data = impl_->readPixels (timeoutMs);
    if (data.empty())
        return {};
    const int w = data[0], h = data[1];
    juce::Image img (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
    juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto px = (juce::uint32) data[(size_t) (2 + (h - 1 - y) * w + x)]; // GL 은 아래에서 위로
            bd.setPixelColour (x, y, juce::Colour ((juce::uint8) (px & 0xff), (juce::uint8) ((px >> 8) & 0xff), (juce::uint8) ((px >> 16) & 0xff)));
        }
    return img;
}

juce::String View::describe()
{
    auto* env = juce::getEnv();
    auto cls = env != nullptr ? screenClass (env) : nullptr;
    if (cls == nullptr || impl_->view.get() == nullptr)
        return "no view";
    auto m = env->GetStaticMethodID (cls, "describe", "(Landroid/view/View;)Ljava/lang/String;");
    if (m == nullptr)
    {
        clearException (env);
        return "no describe";
    }
    auto s = (jstring) env->CallStaticObjectMethod (cls, m, impl_->view.get());
    if (clearException (env) || s == nullptr)
        return "describe failed";
    const auto r = juce::juceString (s);
    env->DeleteLocalRef (s);
    return r;
}

bool View::looksBlank()
{
    const auto data = impl_->readPixels (250);
    return ! data.empty() && mostlyOneColour (reinterpret_cast<const std::uint32_t*> (data.data() + 2), data[0], data[1]);
}

void View::resized() { impl_->host.setBounds (getLocalBounds()); }

void View::visibilityChanged()
{
    if (owner.load() == this && attached())
        impl_->setActive (isShowing());
}

#else

bool available() { return false; }
bool start (juce::String& error)
{
    error = "no X server on this platform";
    return false;
}
bool running() { return false; }
bool hasVulkan() { return false; }
int mappedWindows() { return 0; }
bool openLink (const juce::String& address) { return juce::Process::openDocument (address, {}); }

struct View::Impl
{
};

View::View() : impl_ (std::make_unique<Impl>()) {}
View::~View() = default;
bool View::attach() { return false; }
bool View::attached() const { return false; }
void View::setContentSize (int, int) {}
void View::setView (float, juce::Point<float>) {}
float View::zoom() const { return 1.0f; }
juce::Point<float> View::centre() const { return { 0.5f, 0.5f }; }
void View::setMoveTool (bool) {}
std::vector<int> View::touchForTest (juce::Point<float>, float) { return {}; }
juce::Image View::capture (int) { return {}; }
juce::String View::describe() { return {}; }
bool View::looksBlank() { return false; }
void View::resized() {}
void View::visibilityChanged() {}

#endif
} // namespace pd::winscreen
