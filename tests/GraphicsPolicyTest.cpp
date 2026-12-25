#include "GraphicsPolicy.h"
#include <iostream>

#define CHECK(condition) do { if (!(condition)) { std::cerr << "Failed: " #condition << " at " << __LINE__ << '\n'; return 1; } } while (false)
int main() {
    using namespace GraphicsPolicy;
    State state;
    CHECK(!state.pickerAvailable());
    CHECK(state.status() == "Renderer not initialized");
    CHECK(!state.select("vk:unknown"));
    CHECK(!state.apply());
    state.add({"vk:abcdef","GPU (Vulkan)"});
    state.add({"vk:abcdef","duplicate"});
    state.add({"vk:123456","GPU (Vulkan)"});
    state.add({"mesa:pci-0000_01_00_0","Old GPU (Mesa)"});
    state.add({"mesa:pci-0000;01_00_0","invalid"});
    CHECK(state.options.size() == 4);
    CHECK(state.options[1].label != state.options[2].label);
    CHECK(state.pickerAvailable());
    CHECK(state.select("vk:abcdef"));
    CHECK(state.saved == automatic);
    CHECK(state.canApply());
    CHECK(state.apply());
    CHECK(state.saved == "vk:abcdef");
    CHECK(!state.canApply());
    CHECK(state.select(automatic));
    CHECK(state.apply());
    CHECK(state.saved == automatic);
    CHECK(pciSelector("pci-0000_01_00_0"));
    CHECK(!pciSelector("pci-0000:01:00.0"));
    CHECK(normalizeChoice("mesa:pci-0000_02_00_1") == "mesa:pci-0000_02_00_1");
    CHECK(normalizeChoice("mesa:0") == automatic);
    CHECK(normalizeChoice("vk:bad;command") == automatic);
    State missing;
    missing.load("vk:missing");
    CHECK(missing.pickerAvailable());
    CHECK(missing.choiceLabel() == "Previously selected GPU unavailable");
    CHECK(missing.select(automatic));
    CHECK(missing.canApply() && missing.apply());
    CHECK(!missing.pickerAvailable());
    CHECK(softwareName("llvmpipe (LLVM 20)"));
    CHECK(softwareName("Microsoft Basic Render Driver"));
    CHECK(softwareName("Google SwiftShader"));
    CHECK(!softwareName("Intel HD Graphics 4000"));
    CHECK(!softwareName("NVIDIA GeForce RTX 4060"));
    state.activeBackend = "software";
    state.activeGpu = "CPU";
    state.software = true;
    CHECK(state.status() == "software - CPU (software)");
    return 0;
}
