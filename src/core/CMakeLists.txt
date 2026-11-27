add_library(sppoti_core INTERFACE)

target_include_directories(sppoti_core INTERFACE "${CMAKE_SOURCE_DIR}/src")
target_compile_features(sppoti_core INTERFACE cxx_std_23)
target_compile_options(sppoti_core INTERFACE -Wall -Wextra)
