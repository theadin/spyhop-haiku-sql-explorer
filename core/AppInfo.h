#pragma once

// The name and version of the product.
namespace spyhop::AppInfo {

// The full product name, for window titles, dialogs and prompts (written with a plain hyphen).
// Not for file names or package ids: the short name "Spyhop" is used there.
inline constexpr const char* kDisplayName = "Spyhop - SQL Explorer";

// The version number. It is set in one place only: project(... VERSION ...) in CMakeLists.txt.
inline constexpr const char* kVersion = SPYHOP_VERSION;

// The app's Haiku signature. Keep it in step with app/Spyhop.rdef.in.
inline constexpr const char* kSignature = "application/x-vnd.Spyhop-SQLExplorer";

} // namespace spyhop::AppInfo
