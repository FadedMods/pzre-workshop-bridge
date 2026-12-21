#pragma once
#include <string>
#include <string_view>
namespace pzre {
// Empty means pending, unsupported, or already localized.
std::string offlineText(std::string_view text) noexcept;
}
