# Configure a separate client to catch accidental build-tree dependencies.
if(NOT DEFINED DUNE_PREFIX)
  message(FATAL_ERROR "Pass -DDUNE_PREFIX=<staged installation> before -P")
endif()
get_filename_component(prefix "${DUNE_PREFIX}" ABSOLUTE)
set(cases Required)
if(ALL_MODULES)
  list(APPEND cases Default DataFormats GUI DrawGUI Renderer Repeated PartialCodecs)
elseif(GUI_ONLY)
  list(APPEND cases GUI)
endif()
foreach(case IN LISTS cases)
  set(build "${prefix}/ConsumerBuild/${case}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${CMAKE_CURRENT_LIST_DIR}/Consumer" -B "${build}"
    "-DCMAKE_PREFIX_PATH=${prefix}" "-DALL_MODULES=${ALL_MODULES}" "-DCOMPONENT_TEST=${case}"
    COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build}" --config Release COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${CMAKE_CTEST_COMMAND}" --test-dir "${build}" --output-on-failure -C Release
    COMMAND_ERROR_IS_FATAL ANY)
endforeach()
