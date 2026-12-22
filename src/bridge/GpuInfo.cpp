#include "GpuInfo.h"

// 헤더는 NDK 의 것 (데스크톱은 있으면: 시험용. 없으면 묻지 않는다)
#if (JUCE_ANDROID || JUCE_LINUX) && __has_include (<vulkan/vulkan_core.h>)
 #define PD_VULKAN_PROBE 1
 #define VK_NO_PROTOTYPES 1
 #include <vulkan/vulkan_core.h>
 #include <dlfcn.h>
 #include <cstring>
 #include <vector>
#endif

namespace pd::bridge
{
juce::String GpuInfo::dxvk() const
{
    const auto major = version >> 22, minor = (version >> 12) & 0x3ff;
    const auto atLeast = [&] (std::uint32_t m) { return major > 1 || (major == 1 && minor >= m); };
    if (! found || ! atLeast (1))
        return {};
    return atLeast (3) && robustness2 ? "2.4.1" : "1.10.3";
}

juce::String GpuInfo::describe() const
{
    if (! found)
        return "no Vulkan device";
    return name + ", Vulkan " + juce::String (version >> 22) + "." + juce::String ((version >> 12) & 0x3ff) + "." + juce::String (version & 0xfff)
           + (driver.isNotEmpty() ? ", " + driver : juce::String()) + ", robustness2 " + (robustness2 ? "yes" : "no")
           + ", DXVK " + (dxvk().isNotEmpty() ? dxvk() : juce::String ("-"))
           + (lacks.isEmpty() ? juce::String() : ", lacks " + lacks.joinIntoString (" "));
}

#if PD_VULKAN_PROBE
static GpuInfo probe()
{
    GpuInfo info;
   #if JUCE_ANDROID
    auto* lib = ::dlopen ("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
   #else
    auto* lib = ::dlopen ("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
   #endif
    if (lib == nullptr)
        return info;
    const auto getProc = reinterpret_cast<PFN_vkGetInstanceProcAddr> (::dlsym (lib, "vkGetInstanceProcAddr"));
    if (getProc == nullptr)
        return info;

    const auto createInstance = reinterpret_cast<PFN_vkCreateInstance> (getProc (VK_NULL_HANDLE, "vkCreateInstance"));
    VkApplicationInfo app {};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Pulse";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo create {};
    create.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create.pApplicationInfo = &app;
    VkInstance instance = VK_NULL_HANDLE;
    if (createInstance == nullptr || createInstance (&create, nullptr, &instance) != VK_SUCCESS || instance == VK_NULL_HANDLE)
        return info;

    const auto get = [&] (const char* name) { return getProc (instance, name); };
    const auto destroy = reinterpret_cast<PFN_vkDestroyInstance> (get ("vkDestroyInstance"));
    const auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices> (get ("vkEnumeratePhysicalDevices"));
    const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties> (get ("vkGetPhysicalDeviceProperties"));
    const auto properties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2> (get ("vkGetPhysicalDeviceProperties2"));
    const auto features2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2> (get ("vkGetPhysicalDeviceFeatures2"));
    const auto listExtensions = reinterpret_cast<PFN_vkEnumerateDeviceExtensionProperties> (get ("vkEnumerateDeviceExtensionProperties"));

    std::uint32_t count = 1;
    VkPhysicalDevice device = VK_NULL_HANDLE;
    if (enumerate != nullptr && properties != nullptr && listExtensions != nullptr)
        if (const auto r = enumerate (instance, &count, &device); (r == VK_SUCCESS || r == VK_INCOMPLETE) && count > 0 && device != VK_NULL_HANDLE)
        {
            VkPhysicalDeviceProperties p {};
            properties (device, &p);
            info.found = true;
            info.name = juce::String::fromUTF8 (p.deviceName);
            info.version = p.apiVersion;

            std::uint32_t n = 0;
            listExtensions (device, nullptr, &n, nullptr);
            std::vector<VkExtensionProperties> extensions (n);
            listExtensions (device, nullptr, &n, extensions.data());
            const auto has = [&] (const char* name)
            {
                for (const auto& e : extensions)
                    if (std::strcmp (e.extensionName, name) == 0)
                        return true;
                return false;
            };

            if (VK_API_VERSION_MINOR (p.apiVersion) >= 1 || VK_API_VERSION_MAJOR (p.apiVersion) > 1)
            {
                if (properties2 != nullptr && has (VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME))
                {
                    VkPhysicalDeviceDriverProperties d {};
                    d.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
                    VkPhysicalDeviceProperties2 p2 {};
                    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
                    p2.pNext = &d;
                    properties2 (device, &p2);
                    info.driver = (juce::String::fromUTF8 (d.driverName) + " " + juce::String::fromUTF8 (d.driverInfo)).trim();
                }
                if (features2 != nullptr)
                {
                    VkPhysicalDeviceRobustness2FeaturesEXT robust {};
                    robust.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT;
                    VkPhysicalDeviceTransformFeedbackFeaturesEXT feedback {};
                    feedback.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT;
                    VkPhysicalDeviceShaderDrawParametersFeatures drawParameters {};
                    drawParameters.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES;
                    VkPhysicalDeviceFeatures2 f {};
                    f.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
                    f.pNext = &drawParameters;
                    if (has (VK_EXT_TRANSFORM_FEEDBACK_EXTENSION_NAME))
                        feedback.pNext = std::exchange (f.pNext, &feedback);
                    if (has (VK_EXT_ROBUSTNESS_2_EXTENSION_NAME))
                        robust.pNext = std::exchange (f.pNext, &robust);
                    features2 (device, &f);
                    info.robustness2 = robust.robustBufferAccess2 == VK_TRUE && robust.nullDescriptor == VK_TRUE;

                    const auto& c = f.features;
                    const auto need = [&] (bool ok, const char* name) { if (! ok) info.lacks.add (name); };
                    need (c.geometryShader, "geometryShader");
                    need (c.tessellationShader, "tessellationShader");
                    need (c.dualSrcBlend, "dualSrcBlend");
                    need (c.logicOp, "logicOp");
                    need (c.depthClamp, "depthClamp");
                    need (c.fillModeNonSolid, "fillModeNonSolid");
                    need (c.multiViewport, "multiViewport");
                    need (c.shaderClipDistance, "shaderClipDistance");
                    need (c.textureCompressionBC, "textureCompressionBC");
                    need (c.vertexPipelineStoresAndAtomics, "vertexPipelineStoresAndAtomics");
                    need (c.shaderStorageImageWriteWithoutFormat, "shaderStorageImageWriteWithoutFormat");
                    need (drawParameters.shaderDrawParameters, "shaderDrawParameters");
                    need (feedback.transformFeedback, "transformFeedback");
                    need (feedback.geometryStreams, "geometryStreams");
                    for (const auto* e : { "VK_EXT_host_query_reset", "VK_KHR_image_format_list", "VK_EXT_vertex_attribute_divisor", "VK_EXT_custom_border_color",
                                           "VK_EXT_depth_clip_enable", "VK_KHR_timeline_semaphore", "VK_ANDROID_external_memory_android_hardware_buffer" })
                        need (has (e), e);
                }
            }
        }
    if (destroy != nullptr)
        destroy (instance, nullptr);
    return info; // 라이브러리는 닫지 않는다 (Vortek 도 같은 것을 쓴다)
}
#else
static GpuInfo probe() { return {}; }
#endif

const GpuInfo& gpuInfo()
{
    static const GpuInfo info = probe();
    return info;
}
} // namespace pd::bridge
