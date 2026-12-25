#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif
#include "GraphicsRuntime.h"
#include "GraphicsPlatformApple.h"
#include "ProcessEnvironment.h"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <cstdlib>
#include <set>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dxgi1_6.h>
#include <d3d11.h>
#include <d3d12.h>
#endif
#if !defined(__APPLE__) && __has_include(<vulkan/vulkan.h>) && __has_include(<SDL3/SDL_vulkan.h>)
#define DF_VULKAN_PICKER 1
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <SDL3/SDL_vulkan.h>
#else
#define DF_VULKAN_PICKER 0
#endif

namespace {
using GraphicsPolicy::Option;
struct AdapterInfo {
    std::string name;
    bool software = false;
};
bool renderDriverAvailable(const char* name) {
    for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i) {
        const char* driver = SDL_GetRenderDriver(i);
        if (driver && std::strcmp(driver, name) == 0) return true;
    }
    return false;
}

#if defined(_WIN32)
template<class T> struct ComRelease {
    void operator()(T* ptr) const { if (ptr) ptr->Release(); }
};
template<class T> using Com = std::unique_ptr<T, ComRelease<T>>;
Com<IDXGIFactory1> dxgiFactory() {
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&factory)))) return {};
    return Com<IDXGIFactory1>(factory);
}
std::string utf8(const wchar_t* name) {
    int length = WideCharToMultiByte(CP_UTF8, 0, name, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1) return {};
    std::string value(static_cast<size_t>(length), '\0');
    if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, value.data(), length, nullptr, nullptr)) return {};
    value.pop_back();
    return value;
}
AdapterInfo adapterDescription(IDXGIAdapter1* adapter) {
    DXGI_ADAPTER_DESC1 desc{};
    if (!adapter || FAILED(adapter->GetDesc1(&desc))) return {};
    return {utf8(desc.Description), (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0};
}
size_t windowsGpuCount() {
    auto factory = dxgiFactory();
    if (!factory) return 0;
    size_t count = 0;
    for (UINT i = 0; i < 64; ++i) {
        IDXGIAdapter1* raw = nullptr;
        if (FAILED(factory->EnumAdapters1(i, &raw))) break;
        Com<IDXGIAdapter1> adapter(raw);
        const auto info = adapterDescription(raw);
        if (!info.name.empty() && !info.software && !GraphicsPolicy::softwareName(info.name)) ++count;
    }
    return count;
}
std::string preferredWindowsGpu(DXGI_GPU_PREFERENCE preference) {
    auto factory = dxgiFactory();
    IDXGIFactory6* rawFactory = nullptr;
    if (!factory || FAILED(factory->QueryInterface(__uuidof(IDXGIFactory6), reinterpret_cast<void**>(&rawFactory)))) return {};
    Com<IDXGIFactory6> newer(rawFactory);
    for (UINT i = 0; i < 64; ++i) {
        IDXGIAdapter1* raw = nullptr;
        if (FAILED(newer->EnumAdapterByGpuPreference(i, preference, __uuidof(IDXGIAdapter1), reinterpret_cast<void**>(&raw)))) break;
        Com<IDXGIAdapter1> adapter(raw);
        const auto info = adapterDescription(raw);
        if (!info.name.empty() && !info.software && !GraphicsPolicy::softwareName(info.name)) return info.name;
    }
    return {};
}
AdapterInfo direct3dAdapter(SDL_Renderer* renderer, const std::string& driver) {
    const auto properties = SDL_GetRendererProperties(renderer);
    if (driver == "direct3d11") {
        auto* device = static_cast<ID3D11Device*>(SDL_GetPointerProperty(properties, SDL_PROP_RENDERER_D3D11_DEVICE_POINTER, nullptr));
        IDXGIDevice* raw = nullptr;
        if (!device || FAILED(device->QueryInterface(__uuidof(IDXGIDevice), reinterpret_cast<void**>(&raw)))) return {};
        Com<IDXGIDevice> dxgi(raw);
        IDXGIAdapter* base = nullptr;
        if (FAILED(dxgi->GetAdapter(&base))) return {};
        Com<IDXGIAdapter> adapter(base);
        IDXGIAdapter1* extended = nullptr;
        if (FAILED(adapter->QueryInterface(__uuidof(IDXGIAdapter1), reinterpret_cast<void**>(&extended)))) return {};
        Com<IDXGIAdapter1> owned(extended);
        return adapterDescription(extended);
    }
    if (driver == "direct3d12") {
        auto* device = static_cast<ID3D12Device*>(SDL_GetPointerProperty(properties, SDL_PROP_RENDERER_D3D12_DEVICE_POINTER, nullptr));
        auto factory = dxgiFactory();
        if (!device || !factory) return {};
        const auto luid = device->GetAdapterLuid();
        for (UINT i = 0; i < 64; ++i) {
            IDXGIAdapter1* raw = nullptr;
            if (FAILED(factory->EnumAdapters1(i, &raw))) break;
            Com<IDXGIAdapter1> adapter(raw);
            DXGI_ADAPTER_DESC1 desc{};
            if (SUCCEEDED(adapter->GetDesc1(&desc)) && desc.AdapterLuid.LowPart == luid.LowPart &&
                desc.AdapterLuid.HighPart == luid.HighPart) return adapterDescription(raw);
        }
    }
    return {};
}
#endif

#if defined(__linux__) && !defined(__ANDROID__)
struct LinuxAdapters {
    size_t count = 0;
    std::vector<Option> mesa;
};
std::string lineFrom(const std::filesystem::path& path) {
    std::ifstream file(path);
    std::string value;
    std::getline(file, value);
    return value;
}
std::string pciLabel(const std::filesystem::path& device) {
    auto vendor = lineFrom(device / "vendor"), product = lineFrom(device / "device");
    if (vendor.size() >= 2 && product.size() >= 2) {
        vendor = vendor.substr(2); product = product.substr(2);
        // Prefer the local PCI database if the distribution has installed it.
        for (const char* path : {"/usr/share/hwdata/pci.ids", "/usr/share/misc/pci.ids"}) {
            std::ifstream file(path);
            bool matchedVendor = false;
            for (std::string line; std::getline(file, line);) {
                if (line.empty() || line[0] == '#') continue;
                if (line[0] != '\t') {
                    if (matchedVendor) break;
                    matchedVendor = line.compare(0, vendor.size(), vendor) == 0 &&
                        line.size() > vendor.size() && line[vendor.size()] == ' ';
                } else if (matchedVendor && line.size() > 5 && line.compare(1, product.size(), product) == 0 &&
                    line[1 + product.size()] == ' ') {
                    const auto first = line.find_first_not_of(" \t", 1 + product.size());
                    if (first != std::string::npos) return line.substr(first);
                }
            }
        }
        const char* make = vendor == "8086" ? "Intel" : vendor == "1002" ? "AMD" : vendor == "10de" ? "NVIDIA" : "PCI GPU";
        return std::string(make) + " " + vendor + ":" + product;
    }
    return "PCI GPU";
}
LinuxAdapters linuxAdapters() {
    LinuxAdapters result;
    std::set<std::string> seen;
    std::error_code ec;
    for (std::filesystem::directory_iterator it("/sys/class/drm", ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().filename().string();
        if (name.rfind("card", 0) != 0 || name.size() == 4 ||
            !std::all_of(name.begin() + 4, name.end(), [](unsigned char c){ return std::isdigit(c); })) continue;
        std::error_code deviceError;
        const auto device = std::filesystem::canonical(it->path() / "device", deviceError);
        if (deviceError) continue;
        auto pci = device.filename().string();
        std::replace(pci.begin(), pci.end(), ':', '_');
        std::replace(pci.begin(), pci.end(), '.', '_');
        const auto selector = "pci-" + pci;
        if (!GraphicsPolicy::pciSelector(selector) || !seen.insert(selector).second) continue;
        bool renderNode = false;
        for (std::filesystem::directory_iterator node(device / "drm", deviceError), last; !deviceError && node != last; node.increment(deviceError))
            renderNode |= node->path().filename().string().rfind("renderD", 0) == 0;
        if (!renderNode) continue;
        ++result.count;
        deviceError.clear();
        const auto driver = std::filesystem::canonical(device / "driver", deviceError).filename().string();
        // DRI_PRIME is a Mesa interface, not a generic NVIDIA/OS adapter switch.
        if (driver == "i915" || driver == "xe" || driver == "amdgpu" || driver == "radeon" ||
            driver == "nouveau" || driver == "virtio_gpu")
            result.mesa.push_back({"mesa:" + selector, pciLabel(device) + " (OpenGL/Mesa, " + device.filename().string() + ")"});
    }
    std::sort(result.mesa.begin(), result.mesa.end(), [](const auto& a, const auto& b){return a.id < b.id;});
    return result;
}
#endif

#if DF_VULKAN_PICKER
std::string hex(const unsigned char* bytes, size_t count) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(count*2);
    for (size_t i = 0; i < count; ++i) {
        result += digits[bytes[i] >> 4]; result += digits[bytes[i] & 15];
    }
    return result;
}
struct VulkanAdapter {
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    uint32_t graphicsQueue = 0, presentQueue = 0;
    Option option;
};
struct VulkanProbe {
    bool loaded = false;
    VkInstance instance = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr get = nullptr;
    PFN_vkDestroyInstance destroy = nullptr;
    std::vector<VulkanAdapter> adapters;
    ~VulkanProbe() {
        if (instance && destroy) destroy(instance, nullptr);
        if (loaded) SDL_Vulkan_UnloadLibrary();
    }
    template<class T> T proc(const char* name) const { return reinterpret_cast<T>(get(instance, name)); }
    bool open() {
        if (!renderDriverAvailable("vulkan") || !SDL_Vulkan_LoadLibrary(nullptr)) return false;
        loaded = true;
        get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        if (!get) return false;
        const auto create = proc<PFN_vkCreateInstance>("vkCreateInstance");
        const auto enumExt = proc<PFN_vkEnumerateInstanceExtensionProperties>("vkEnumerateInstanceExtensionProperties");
        if (!create || !enumExt) return false;
        uint32_t count = 0;
        const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!extensions || count == 0 || count > 64) return false;
        std::vector<const char*> enabled(extensions, extensions + count);
        uint32_t extCount = 0;
        if (enumExt(nullptr, &extCount, nullptr) != VK_SUCCESS || extCount > 4096) return false;
        std::vector<VkExtensionProperties> ext(extCount);
        if (enumExt(nullptr, &extCount, ext.data()) != VK_SUCCESS) return false;
        auto enableIfAvailable = [&](const char* name) {
            const bool available = std::any_of(ext.begin(), ext.end(), [&](const auto& e){return std::strcmp(e.extensionName, name) == 0;});
            if (available && std::none_of(enabled.begin(), enabled.end(), [&](const char* e){return std::strcmp(e, name) == 0;}))
                enabled.push_back(name);
        };
        // SDL's own Vulkan renderer expects this extension when available.
        enableIfAvailable(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
        uint32_t version = VK_API_VERSION_1_0;
        if (const auto enumerateVersion = proc<PFN_vkEnumerateInstanceVersion>("vkEnumerateInstanceVersion"))
            if (enumerateVersion(&version) != VK_SUCCESS) version = VK_API_VERSION_1_0;
        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "Dorfplatformer Timetravel";
        app.apiVersion = version >= VK_API_VERSION_1_1 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_0;
        VkInstanceCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        info.pApplicationInfo = &app;
        info.enabledExtensionCount = static_cast<uint32_t>(enabled.size());
        info.ppEnabledExtensionNames = enabled.data();
        if (create(&info, nullptr, &instance) != VK_SUCCESS) return false;
        destroy = proc<PFN_vkDestroyInstance>("vkDestroyInstance");
        const auto enumerate = proc<PFN_vkEnumeratePhysicalDevices>("vkEnumeratePhysicalDevices");
        const auto properties = proc<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");
        const auto properties2 = app.apiVersion >= VK_API_VERSION_1_1 ?
            proc<PFN_vkGetPhysicalDeviceProperties2>("vkGetPhysicalDeviceProperties2") : nullptr;
        const auto queues = proc<PFN_vkGetPhysicalDeviceQueueFamilyProperties>("vkGetPhysicalDeviceQueueFamilyProperties");
        const auto deviceExt = proc<PFN_vkEnumerateDeviceExtensionProperties>("vkEnumerateDeviceExtensionProperties");
        if (!destroy || !enumerate || !properties || !queues || !deviceExt) return false;
        uint32_t devices = 0;
        if (enumerate(instance, &devices, nullptr) != VK_SUCCESS || devices == 0 || devices > 64) return false;
        std::vector<VkPhysicalDevice> physicals(devices);
        if (enumerate(instance, &devices, physicals.data()) != VK_SUCCESS) return false;
        for (uint32_t i = 0; i < devices; ++i) {
            auto physical = physicals[i];
            VkPhysicalDeviceProperties p{};
            properties(physical, &p);
            if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU || GraphicsPolicy::softwareName(p.deviceName)) continue;
            uint32_t qsize = 0, esize = 0;
            queues(physical, &qsize, nullptr);
            if (!qsize || qsize > 256 || deviceExt(physical, nullptr, &esize, nullptr) != VK_SUCCESS || esize > 4096) continue;
            std::vector<VkQueueFamilyProperties> families(qsize);
            queues(physical, &qsize, families.data());
            std::vector<VkExtensionProperties> deviceExtensions(esize);
            if (deviceExt(physical, nullptr, &esize, deviceExtensions.data()) != VK_SUCCESS ||
                std::none_of(deviceExtensions.begin(), deviceExtensions.end(), [](const auto& e){
                    return std::strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
                })) continue;
            uint32_t graphics = qsize, present = qsize;
            for (uint32_t q = 0; q < qsize; ++q) {
                if (!families[q].queueCount) continue;
                const bool g = (families[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0;
                const bool show = SDL_Vulkan_GetPresentationSupport(instance, physical, q);
                if (g && show) { graphics = present = q; break; }
                if (g && graphics == qsize) graphics = q;
                if (show && present == qsize) present = q;
            }
            if (graphics == qsize || present == qsize) continue;
            std::string id;
            if (properties2 && p.apiVersion >= VK_API_VERSION_1_1) {
                VkPhysicalDeviceIDProperties identity{};
                identity.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
                VkPhysicalDeviceProperties2 props{};
                props.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
                props.pNext = &identity;
                properties2(physical, &props);
                if (std::any_of(std::begin(identity.deviceUUID), std::end(identity.deviceUUID), [](auto b){return b != 0;}))
                    id = "vk:" + hex(identity.deviceUUID, VK_UUID_SIZE);
            }
            if (id.empty()) id = "vk:" + std::to_string(p.vendorID) + "-" + std::to_string(p.deviceID) +
                "-" + hex(p.pipelineCacheUUID, VK_UUID_SIZE) + "-" + std::to_string(i);
            // Do not collapse otherwise identical adapters with a broken UUID.
            if (std::any_of(adapters.begin(), adapters.end(), [&](const auto& a){return a.option.id == id;}))
                id += "-" + std::to_string(i);
            adapters.push_back({physical, graphics, present, {id, std::string(p.deviceName) + " (Vulkan)"}});
        }
        return !adapters.empty();
    }
    SDL_Renderer* create(SDL_Window* window, const std::string& id) {
        const auto selected = std::find_if(adapters.begin(), adapters.end(), [&](const auto& a){return a.option.id == id;});
        if (selected == adapters.end()) return nullptr;
        // SDL recreates the window for Vulkan and validates the real surface
        // while initializing the renderer. A failed initialization falls back.
        const auto props = SDL_CreateProperties();
        if (!props) return nullptr;
        SDL_Renderer* renderer = nullptr;
        if (SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, "vulkan") &&
            SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, window) &&
            SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_INSTANCE_POINTER, instance) &&
            SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_PHYSICAL_DEVICE_POINTER, selected->physical) &&
            SDL_SetNumberProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_GRAPHICS_QUEUE_FAMILY_INDEX_NUMBER, selected->graphicsQueue) &&
            SDL_SetNumberProperty(props, SDL_PROP_RENDERER_CREATE_VULKAN_PRESENT_QUEUE_FAMILY_INDEX_NUMBER, selected->presentQueue))
            renderer = SDL_CreateRendererWithProperties(props);
        SDL_DestroyProperties(props);
        if (renderer && SDL_GetPointerProperty(SDL_GetRendererProperties(renderer), SDL_PROP_RENDERER_VULKAN_PHYSICAL_DEVICE_POINTER, nullptr) != selected->physical) {
            SDL_DestroyRenderer(renderer);
            renderer = nullptr;
        }
        return renderer;
    }
};
AdapterInfo vulkanAdapter(SDL_Renderer* renderer) {
    const auto props = SDL_GetRendererProperties(renderer);
    const auto instance = static_cast<VkInstance>(SDL_GetPointerProperty(props, SDL_PROP_RENDERER_VULKAN_INSTANCE_POINTER, nullptr));
    const auto physical = static_cast<VkPhysicalDevice>(SDL_GetPointerProperty(props, SDL_PROP_RENDERER_VULKAN_PHYSICAL_DEVICE_POINTER, nullptr));
    if (!instance || !physical) return {};
    const auto get = reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
    if (!get) return {};
    const auto properties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(get(instance, "vkGetPhysicalDeviceProperties"));
    if (!properties) return {};
    VkPhysicalDeviceProperties p{};
    properties(physical, &p);
    return {p.deviceName, p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU};
}
#endif

AdapterInfo inspectRenderer(SDL_Renderer* renderer, std::string& backend) {
    const char* name = SDL_GetRendererName(renderer);
    const std::string driver = name ? name : "unknown";
    backend = driver;
    AdapterInfo result;
    if (driver == "software") return {"CPU", true};
#if SDL_VERSION_ATLEAST(3,4,0)
    if (driver == "gpu") {
        if (auto* device = SDL_GetGPURendererDevice(renderer)) {
            const char* api = SDL_GetGPUDeviceDriver(device);
            if (api) backend += std::string(" / ") + api;
            const auto props = SDL_GetGPUDeviceProperties(device);
            const char* gpu = SDL_GetStringProperty(props, SDL_PROP_GPU_DEVICE_NAME_STRING, "");
            result.name = gpu ? gpu : "";
        }
    }
#endif
#if defined(_WIN32)
    if (driver == "direct3d11" || driver == "direct3d12") result = direct3dAdapter(renderer, driver);
#endif
#if defined(__APPLE__)
    if (driver == "metal") result.name = GraphicsPlatform::metalRendererDevice(renderer);
#endif
#if DF_VULKAN_PICKER
    if (driver == "vulkan") result = vulkanAdapter(renderer);
#endif
    if ((driver == "opengl" || driver == "opengles2" || driver == "opengles") && SDL_GL_GetCurrentContext()) {
#if defined(_WIN32)
        using GetString = const unsigned char* (APIENTRY *)(unsigned int);
#else
        using GetString = const unsigned char* (*)(unsigned int);
#endif
        const auto getString = reinterpret_cast<GetString>(SDL_GL_GetProcAddress("glGetString"));
        if (getString) {
            // GL_RENDERER is valid for both desktop GL and GLES.
            const auto* value = getString(0x1F01);
            if (value) result.name = reinterpret_cast<const char*>(value);
        }
    }
    result.software |= GraphicsPolicy::softwareName(result.name);
    return result;
}

// The engine uses texture render targets for both the world and UI canvas.
// A renderer that cannot create one is not a usable accelerated backend.
bool supportsRenderTargets(SDL_Renderer* renderer) {
    auto* test = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, 32, 32);
    if (!test) return false;
    const bool ok = SDL_SetRenderTarget(renderer, test) && SDL_SetRenderTarget(renderer, nullptr);
    SDL_DestroyTexture(test);
    return ok;
}
SDL_Renderer* checked(SDL_Renderer* renderer) {
    if (renderer && !supportsRenderTargets(renderer)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Renderer lacks required render targets: %s", SDL_GetError());
        SDL_DestroyRenderer(renderer);
        return nullptr;
    }
    return renderer;
}
std::vector<const char*> nativeDriverOrder() {
#if defined(_WIN32)
    return {"direct3d12", "direct3d11", "gpu", "vulkan", "opengl", "direct3d", "opengles2"};
#elif defined(__APPLE__)
    return {"metal", "gpu", "opengl", "opengles2"};
#elif defined(__ANDROID__)
    return {"opengles2", "vulkan", "gpu", "opengl"};
#else
    // Keep older Intel/AMD devices and Wayland/X11 working without requiring Vulkan.
    return {"opengl", "vulkan", "opengles2", "gpu"};
#endif
}
}

struct GraphicsRuntime::Impl {
    bool mesaReady = false;
    bool mesaSetByGame = false;
#if defined(__linux__) && !defined(__ANDROID__)
    LinuxAdapters linuxInfo;
#endif
#if DF_VULKAN_PICKER
    std::unique_ptr<VulkanProbe> activeVulkan;
#endif
};
GraphicsRuntime::GraphicsRuntime() : impl_(std::make_unique<Impl>()) {}
GraphicsRuntime::~GraphicsRuntime() = default;
void GraphicsRuntime::release() noexcept {
#if defined(__linux__) && !defined(__ANDROID__)
    if (impl_->mesaSetByGame) {
        ::unsetenv("DRI_PRIME");
        impl_->mesaSetByGame = false;
    }
#endif
#if DF_VULKAN_PICKER
    impl_->activeVulkan.reset();
#endif
}
void GraphicsRuntime::prepareBeforeVideo() {
#if defined(__linux__) && !defined(__ANDROID__)
    impl_->linuxInfo = linuxAdapters();
    if (state.saved.rfind("mesa:", 0) == 0) {
        const auto selected = std::find_if(impl_->linuxInfo.mesa.begin(), impl_->linuxInfo.mesa.end(),
            [&](const auto& option){return state.saved == option.id;});
        if (selected != impl_->linuxInfo.mesa.end()) {
            const auto existing = ProcessEnvironment::get("DRI_PRIME");
            impl_->mesaSetByGame = existing.empty() &&
                ::setenv("DRI_PRIME", state.saved.substr(5).c_str(), 1) == 0;
            impl_->mesaReady = existing == state.saved.substr(5) || impl_->mesaSetByGame;
        }
    }
#endif
}

SDL_Renderer* GraphicsRuntime::create(SDL_Window* window) {
    using namespace GraphicsPolicy;
    size_t nativeCount = 0, vulkanCount = 0;
#if defined(_WIN32)
    nativeCount = windowsGpuCount();
#elif defined(__APPLE__)
    const auto apple = GraphicsPlatform::appleDevices();
    nativeCount = apple.count;
#elif defined(__linux__) && !defined(__ANDROID__)
    nativeCount = impl_->linuxInfo.count;
#endif
#if DF_VULKAN_PICKER
    auto probe = std::make_unique<VulkanProbe>();
    if (probe->open()) vulkanCount = probe->adapters.size();
    else probe.reset();
#endif
    // Show exact devices if multiple adapters are detected, or if a previously
    // chosen device still exists. Do not list software CPU Vulkan adapters.
    const bool multiple = std::max(nativeCount, vulkanCount) > 1;
#if DF_VULKAN_PICKER
    if (probe && (multiple || state.saved.rfind("vk:",0)==0))
        for (const auto& a : probe->adapters) state.add(a.option);
#endif
#if defined(__linux__) && !defined(__ANDROID__)
    if (multiple || state.saved.rfind("mesa:",0)==0)
        for (const auto& a : impl_->linuxInfo.mesa) state.add(a);
#elif defined(__APPLE__)
    if (multiple || state.saved.rfind("metal:",0)==0)
        for (const auto& a : apple.exact) state.add(a);
    if (multiple && apple.exact.empty()) {
        state.add({highPerformance, "System-preferred GPU" + (apple.systemName.empty() ? "" : " (" + apple.systemName + ")")});
        if (!apple.lowPowerName.empty()) state.add({lowPower, "Prefer low-power GPU (" + apple.lowPowerName + ")"});
    }
#elif defined(_WIN32)
    // SDL GPU/D3D12 uses DXGI GPU preference when direct Vulkan selection is
    // unavailable. Preferences are not promises of an exact physical adapter.
#ifdef SDL_HINT_RENDER_GPU_LOW_POWER
    if (multiple && vulkanCount < nativeCount && renderDriverAvailable("gpu")) {
        const auto high = preferredWindowsGpu(DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE);
        const auto low = preferredWindowsGpu(DXGI_GPU_PREFERENCE_MINIMUM_POWER);
        state.add({highPerformance, "Prefer high-performance GPU" + (high.empty() ? "" : " (" + high + ")")});
        state.add({lowPower, "Prefer low-power GPU" + (low.empty() ? "" : " (" + low + ")")});
    }
#endif
#endif
    const auto requested = state.saved;
    const bool known = state.find(requested) != nullptr;
    auto accept = [&](SDL_Renderer* renderer) {
        const auto adapter = inspectRenderer(renderer, state.activeBackend);
        state.activeGpu = adapter.name;
        state.software = adapter.software;
        SDL_Log("Graphics: active renderer=%s adapter=%s software=%d", state.activeBackend.c_str(),
            state.activeGpu.empty() ? "not reported" : state.activeGpu.c_str(), state.software);
        if (state.software) {
            if (!state.notice.empty()) state.notice += " ";
            state.notice += "Software rendering is active. Check GPU drivers.";
        }
        return renderer;
    };
    const char* overrideHint = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
    const std::string external = overrideHint ? overrideHint : "";
    if (!external.empty()) {
        if (auto* renderer = checked(SDL_CreateRenderer(window, nullptr))) {
            if (requested != automatic) state.notice = "SDL_RENDER_DRIVER override is active; saved GPU selection may not be applied.";
            return accept(renderer);
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Explicit SDL renderer failed: %s", SDL_GetError());
        state.notice = "External renderer failed; using automatic fallback.";
    }
    if (external.empty() && known && requested != automatic) {
#if DF_VULKAN_PICKER
        if (probe && requested.rfind("vk:",0)==0) {
            if (auto* renderer = checked(probe->create(window, requested))) {
                impl_->activeVulkan = std::move(probe);
                return accept(renderer);
            }
        }
#endif
#if defined(__APPLE__)
        if (requested.rfind("metal:",0)==0)
            if (auto* renderer = checked(GraphicsPlatform::createMetalRenderer(window, requested))) return accept(renderer);
#endif
        if (requested.rfind("mesa:",0)==0 && impl_->mesaReady) {
            if (auto* renderer = checked(SDL_CreateRenderer(window, "opengl"))) {
                std::string backend;
                if (!inspectRenderer(renderer, backend).software) {
                    state.notice = "Mesa PCI preference applied; the active GPU is reported above when available.";
                    return accept(renderer);
                }
                SDL_DestroyRenderer(renderer);
            }
        }
        if (requested == highPerformance || requested == lowPower) {
            const char* low = requested == lowPower ? "1" : "0";
#ifdef SDL_HINT_RENDER_GPU_LOW_POWER
            SDL_SetHintWithPriority(SDL_HINT_RENDER_GPU_LOW_POWER, low, SDL_HINT_OVERRIDE);
#endif
            SDL_SetHintWithPriority(SDL_HINT_RENDER_METAL_PREFER_LOW_POWER_DEVICE, low, SDL_HINT_OVERRIDE);
#if defined(__APPLE__)
            const char* driver = "metal";
#else
            const char* driver = "gpu";
#endif
            if (auto* renderer = checked(SDL_CreateRenderer(window, driver))) {
                std::string backend;
                if (!inspectRenderer(renderer, backend).software) {
                    state.notice = "GPU preference applied; the operating system/driver makes the final adapter choice.";
                    return accept(renderer);
                }
                SDL_DestroyRenderer(renderer);
            }
#ifdef SDL_HINT_RENDER_GPU_LOW_POWER
            SDL_ResetHint(SDL_HINT_RENDER_GPU_LOW_POWER);
#endif
            SDL_ResetHint(SDL_HINT_RENDER_METAL_PREFER_LOW_POWER_DEVICE);
        }
        SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Requested GPU '%s' unavailable: %s", requested.c_str(), SDL_GetError());
        state.notice = "Requested GPU could not initialize; automatic hardware fallback used.";
    } else if (external.empty() && !known) {
        state.notice = "Previously selected GPU is unavailable; automatic hardware fallback used.";
    }

    // Drop the probing instance before ordinary renderer creation. An external
    // instance only survives when SDL is using one of its physical devices.
#if DF_VULKAN_PICKER
    probe.reset();
#endif
#if defined(__linux__) && !defined(__ANDROID__)
    if (impl_->mesaSetByGame) {
        ::unsetenv("DRI_PRIME");
        impl_->mesaSetByGame = false;
    }
#endif
    std::string softwareBackend;
    for (const char* driver : nativeDriverOrder()) {
        if (!renderDriverAvailable(driver)) continue;
        SDL_Renderer* renderer = checked(SDL_CreateRenderer(window, driver));
        if (!renderer) {
            SDL_LogWarn(SDL_LOG_CATEGORY_RENDER, "Renderer %s not available: %s", driver, SDL_GetError());
            continue;
        }
        std::string backend;
        if (!inspectRenderer(renderer, backend).software) return accept(renderer);
        if (softwareBackend.empty()) softwareBackend = driver;
        SDL_DestroyRenderer(renderer);
    }
    if (!softwareBackend.empty())
        if (auto* renderer = checked(SDL_CreateRenderer(window, softwareBackend.c_str()))) return accept(renderer);
    if (auto* renderer = checked(SDL_CreateRenderer(window, "software"))) return accept(renderer);
    return nullptr;
}
