if(NOT TARGET DuneShaderc::Library)
  find_path(DUNE_SHADERC_INCLUDE_DIR shaderc/shaderc.hpp HINTS "$ENV{VULKAN_SDK}/include")
  find_library(DUNE_SHADERC_LIBRARY NAMES shaderc_shared shaderc
    HINTS "$ENV{VULKAN_SDK}/lib" "$ENV{VULKAN_SDK}/Lib")
  mark_as_advanced(DUNE_SHADERC_INCLUDE_DIR DUNE_SHADERC_LIBRARY)
  if(DUNE_SHADERC_INCLUDE_DIR AND DUNE_SHADERC_LIBRARY AND NOT DUNE_SHADERC_LIBRARY MATCHES "\\.a$")
    add_library(DuneShaderc::Library UNKNOWN IMPORTED)
    set_target_properties(DuneShaderc::Library PROPERTIES IMPORTED_LOCATION "${DUNE_SHADERC_LIBRARY}"
      INTERFACE_INCLUDE_DIRECTORIES "${DUNE_SHADERC_INCLUDE_DIR}")
  endif()
endif()
