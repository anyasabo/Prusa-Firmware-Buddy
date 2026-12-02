#pragma once
// Test stub: HAS_CHAMBER_API on. On: XL, CORE One and CORE One L (ProjectOptions.cmake). Off: the
// other printers. The test target puts this directory before the generated option headers.

#define HAS_CHAMBER_API() 1

#ifdef __cplusplus
namespace option {
inline constexpr bool has_chamber_api = true;
}
#endif
