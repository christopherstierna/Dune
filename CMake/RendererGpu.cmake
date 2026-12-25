# Linux uses the installed Vulkan SDK when available. Keep CPU-only builds
# possible on desktops with just the window and image dependencies.
set(dune_vulkan OFF)
set(dune_shaderc OFF)
file(MAKE_DIRECTORY "${PROJECT_BINARY_DIR}/Generated")
target_include_directories(DuneRenderer PRIVATE "${PROJECT_BINARY_DIR}/Generated")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR DUNE_TEST_VULKAN)
  find_package(Vulkan 1.1 QUIET COMPONENTS glslc)
  if(Vulkan_FOUND AND TARGET Vulkan::glslc)
    set(dune_vulkan ON)
    target_sources(DuneRenderer PRIVATE Source/Renderer/Vulkan.cpp Source/Renderer/VulkanSurface.cpp)
    target_compile_definitions(DuneRenderer PRIVATE DUNE_RENDERER_VULKAN=1)
    target_link_libraries(DuneRenderer PRIVATE Vulkan::Vulkan)
    foreach(pass IN ITEMS Raster Present)
      set(output "${PROJECT_BINARY_DIR}/Generated/${pass}Spirv.inc")
      set(defines -DDUNE_SPIRV=1)
      if(pass STREQUAL "Present")
        list(APPEND defines -DDUNE_PRESENT=1)
      endif()
      add_custom_command(OUTPUT "${output}"
        COMMAND Vulkan::glslc -x hlsl -fshader-stage=compute --target-env=vulkan1.1
          ${defines} -O -mfmt=c "${PROJECT_SOURCE_DIR}/Source/Renderer/Raster.hlsl" -o "${output}"
        DEPENDS "${PROJECT_SOURCE_DIR}/Source/Renderer/Raster.hlsl"
        VERBATIM)
      target_sources(DuneRenderer PRIVATE "${output}")
    endforeach()
    # Optional runtime compilation of user shaders. Built-in pipelines use
    # embedded SPIR-V and require only the Vulkan loader at runtime.
    include("${PROJECT_SOURCE_DIR}/CMake/FindDuneShaderc.cmake")
    if(TARGET DuneShaderc::Library)
      set(dune_shaderc ON)
      target_link_libraries(DuneRenderer PRIVATE DuneShaderc::Library)
      target_compile_definitions(DuneRenderer PRIVATE DUNE_RENDERER_SHADERC=1)
    endif()
    message(STATUS "Dune Vulkan renderer enabled, runtime shader compiler: ${dune_shaderc}")
  elseif(DUNE_TEST_VULKAN)
    message(FATAL_ERROR "Vulkan tests require the Vulkan SDK including glslc")
  else()
    message(STATUS "Vulkan SDK with glslc not found, using the software renderer")
  endif()
endif()

if(WIN32 OR dune_shaderc)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/Source/Renderer/Raster.hlsl")
  file(READ "${PROJECT_SOURCE_DIR}/Source/Renderer/Raster.hlsl" dune_hlsl)
  configure_file("${PROJECT_SOURCE_DIR}/CMake/Raster.inc.in"
    "${PROJECT_BINARY_DIR}/Generated/Raster.inc" @ONLY)
  unset(dune_hlsl)
endif()
if(WIN32)
  target_sources(DuneRenderer PRIVATE Source/Renderer/Direct2D.cpp)
  target_link_libraries(DuneRenderer PRIVATE d3d11 dxgi d3dcompiler)
endif()
