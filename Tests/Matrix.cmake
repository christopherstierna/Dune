# Run from the repository root with cmake -P Tests/Matrix.cmake.
cmake_minimum_required(VERSION 3.25)
foreach(preset IN ITEMS core math gui gui-renderer renderer audio formats all shared asan tsan)
  message(STATUS "Checking ${preset}")
  execute_process(COMMAND "${CMAKE_COMMAND}" --preset "${preset}" COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${CMAKE_COMMAND}" --build --preset "${preset}" COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND "${CMAKE_CTEST_COMMAND}" --preset "${preset}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
