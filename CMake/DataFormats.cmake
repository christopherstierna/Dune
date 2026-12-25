# The bounded codecs need only C++23. Each can be omitted from a smaller build
# without disabling the public API or imposing a dependency on another reader.
foreach(codec IN ITEMS Json Yaml Toml Csv)
  string(TOUPPER "${codec}" key)
  option(DUNE_DATA_${key} "Build the ${codec} codec in DataFormats" ON)
  mark_as_advanced(DUNE_DATA_${key})
  if(DUNE_DATA_${key})
    target_compile_definitions(DuneDataFormats PRIVATE DUNE_DATA_${key}=1)
    if(NOT codec STREQUAL "Csv")
      target_sources(DuneDataFormats PRIVATE Source/DataFormats/${codec}.cpp)
    endif()
  endif()
endforeach()
