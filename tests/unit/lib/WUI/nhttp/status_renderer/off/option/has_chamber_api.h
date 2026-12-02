#pragma once
// Test stub: HAS_CHAMBER_API off. On: XL, CORE One and CORE One L (ProjectOptions.cmake). Off: the
// other printers. The test target puts this directory before the generated option headers.

#define HAS_CHAMBER_API() 0

#ifdef __cplusplus
namespace option {
inline constexpr bool has_chamber_api = false;
}
#endif
