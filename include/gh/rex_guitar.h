#pragma once

namespace rex {
class IModule;
}

namespace gh {

// Static ReXGlue module. Register alongside the other Prospero providers
// in OnRegisterModules and select "guitar" in hid.drivers.
rex::IModule* guitar_module() noexcept;

}  // namespace gh
