#pragma once

#include <Dune/Core/System.hpp>

namespace dune::detail {
std::filesystem::path MacSystemPath(SystemLocation location);
std::filesystem::path MacApplicationBase(ApplicationFolder folder);
std::string MacVersion();
} // namespace dune::detail
