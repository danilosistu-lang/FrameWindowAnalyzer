#pragma once

// Version information shared by the Geode mod and fwacli.

#define FWA_VERSION_MAJOR 1
#define FWA_VERSION_MINOR 0
#define FWA_VERSION_PATCH 0
#define FWA_VERSION_STRING "1.0.0"
#define FWA_VERSION TD_COPY("v" FWA_VERSION_STRING)

namespace fwa {

struct Version {
    int major = FWA_VERSION_MAJOR;
    int minor = FWA_VERSION_MINOR;
    int patch = FWA_VERSION_PATCH;

    constexpr bool operator==(const Version&) const noexcept = default;

    const char* toString() const noexcept { return FWA_VERSION_STRING; }
};

inline constexpr Version kVersion{};

} // namespace fwa
