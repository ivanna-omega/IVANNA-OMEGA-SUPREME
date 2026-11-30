# CMakeLists standalone de P8 Compilador de Experiencia (Frente E, 2026-11-24).
#
# Módulo NUEVO e independiente: no toca JNI, UI ni el daemon. Cableado
# 2026-11-24 (rama corona-cableado): su .cpp va en los .so de la app y
# FusedChain lo usa vía compileExperience()/applyCompiledExperience()
# (tras flag default OFF). Patrón standalone de P6 (universal_hearing):
#   cmake -S app/src/main/cpp/fused/experience_compiler -B /tmp/p8_build \
#         -DCMAKE_CXX_COMPILER=g++-14
#   cmake --build /tmp/p8_build
#   ctest --test-dir /tmp/p8_build --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(ivanna_experience_compiler_tests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

enable_testing()

add_executable(test_experience_compiler
  experience_compiler_test.cpp
  experience_compiler.cpp
)
target_include_directories(test_experience_compiler PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_experience_compiler PRIVATE -Wall -Wextra)
# Igual que P6 (v2.5.491): GCC 14.3.0 sufre un ICE en el test en -O3.
set_source_files_properties(experience_compiler_test.cpp
  PROPERTIES COMPILE_OPTIONS "-O0")

add_test(NAME test_experience_compiler COMMAND test_experience_compiler)

# P8.4 (2026-11-30): adaptador + suite T1–T16. Mismo patrón standalone.
add_executable(test_experience_adapter
  experience_adapter_test.cpp
  experience_adapter.cpp
  experience_compiler.cpp
)
target_include_directories(test_experience_adapter PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_experience_adapter PRIVATE -Wall -Wextra)
set_source_files_properties(experience_adapter_test.cpp
  PROPERTIES COMPILE_OPTIONS "-O0")

add_test(NAME test_experience_adapter COMMAND test_experience_adapter)
