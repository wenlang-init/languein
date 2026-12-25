cmake_minimum_required(VERSION 3.20)
project(pinyin9 VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(PINYIN9_BUILD_TESTS "Build pinyin9 unit tests and benchmarks" ON)

add_library(pinyin9 STATIC
    src/pinyin9_engine.c
    src/pinyin9_lexicon.c
    src/pinyin9_utils.c
)
add_library(pinyin9::pinyin9 ALIAS pinyin9)
target_include_directories(pinyin9
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(pinyin9 PUBLIC c_std_11)
if(NOT WIN32)
    target_link_libraries(pinyin9 PUBLIC m)
endif()
if(MSVC)
    target_compile_options(pinyin9 PRIVATE /W4)
    target_compile_definitions(pinyin9 PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(pinyin9 PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

add_executable(pinyin9_cli src/main.c)
target_link_libraries(pinyin9_cli PRIVATE pinyin9)
if(MSVC)
    target_compile_options(pinyin9_cli PRIVATE /W4)
    target_compile_definitions(pinyin9_cli PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(pinyin9_cli PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

add_executable(pinyin9_quickstart examples/quickstart.c)
target_link_libraries(pinyin9_quickstart PRIVATE pinyin9)
if(MSVC)
    target_compile_options(pinyin9_quickstart PRIVATE /W4)
    target_compile_definitions(pinyin9_quickstart PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(pinyin9_quickstart PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(WIN32)
    add_executable(pinyin9_gui WIN32 examples/gui_demo.c)
    target_link_libraries(pinyin9_gui PRIVATE pinyin9 user32 gdi32 comctl32 shell32)
    target_compile_definitions(pinyin9_gui PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(pinyin9_gui PRIVATE /W4)
        target_compile_definitions(pinyin9_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(pinyin9_gui PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endif()

if(PINYIN9_BUILD_TESTS)
    enable_testing()
    add_executable(pinyin9_tests tests/test_pinyin9.c)
    target_link_libraries(pinyin9_tests PRIVATE pinyin9)
    if(MSVC)
        target_compile_options(pinyin9_tests PRIVATE /W4)
        target_compile_definitions(pinyin9_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(pinyin9_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    add_test(NAME unit COMMAND pinyin9_tests)

    add_executable(pinyin9_bench tests/bench_pinyin9.c)
    target_link_libraries(pinyin9_bench PRIVATE pinyin9)
    if(MSVC)
        target_compile_options(pinyin9_bench PRIVATE /W4)
        target_compile_definitions(pinyin9_bench PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(pinyin9_bench PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_test(NAME cli_integration
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.py $<TARGET_FILE:pinyin9_cli>)
    endif()
    if(WIN32)
        add_test(NAME gui_selftest
                 COMMAND ${CMAKE_COMMAND}
                         -DGUI=$<TARGET_FILE:pinyin9_gui>
                         -DLOG=${CMAKE_CURRENT_BINARY_DIR}/gui_selftest.log
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gui_selftest.cmake)
    endif()
endif()

# ---------------------------------------------------------------------------
# T26: 26-key full keyboard pinyin input engine (independent library + demos)
# ---------------------------------------------------------------------------
add_library(t26 STATIC
    src/t26_engine.c
    src/t26_lexicon.c
    src/t26_utils.c
)
add_library(t26::t26 ALIAS t26)
target_include_directories(t26
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(t26 PUBLIC c_std_11)
if(NOT WIN32)
    target_link_libraries(t26 PUBLIC m)
endif()
if(MSVC)
    target_compile_options(t26 PRIVATE /W4)
    target_compile_definitions(t26 PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(t26 PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

add_executable(t26_cli src/t26_cli.c)
target_link_libraries(t26_cli PRIVATE t26)
if(MSVC)
    target_compile_options(t26_cli PRIVATE /W4)
    target_compile_definitions(t26_cli PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(t26_cli PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

add_executable(t26_quickstart examples/t26_quickstart.c)
target_link_libraries(t26_quickstart PRIVATE t26)
if(MSVC)
    target_compile_options(t26_quickstart PRIVATE /W4)
    target_compile_definitions(t26_quickstart PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(t26_quickstart PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(WIN32)
    add_executable(t26_gui WIN32 examples/t26_gui.c)
    target_link_libraries(t26_gui PRIVATE t26 user32 gdi32 comctl32 shell32)
    target_compile_definitions(t26_gui PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(t26_gui PRIVATE /W4)
        target_compile_definitions(t26_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(t26_gui PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endif()

if(PINYIN9_BUILD_TESTS)
    add_executable(t26_tests tests/test_t26.c)
    target_link_libraries(t26_tests PRIVATE t26)
    if(MSVC)
        target_compile_options(t26_tests PRIVATE /W4)
        target_compile_definitions(t26_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(t26_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    add_test(NAME t26_unit COMMAND t26_tests)

    add_executable(t26_bench tests/bench_t26.c)
    target_link_libraries(t26_bench PRIVATE t26)
    if(MSVC)
        target_compile_options(t26_bench PRIVATE /W4)
        target_compile_definitions(t26_bench PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(t26_bench PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()

    if(Python3_Interpreter_FOUND)
        add_test(NAME t26_cli_integration
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_t26_cli.py $<TARGET_FILE:t26_cli>)
    endif()
    if(WIN32)
        add_test(NAME t26_gui_selftest
                 COMMAND ${CMAKE_COMMAND}
                         -DGUI=$<TARGET_FILE:t26_gui>
                         -DLOG=${CMAKE_CURRENT_BINARY_DIR}/t26_gui_selftest.log
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gui_selftest.cmake)
    endif()
endif()

# ---------------------------------------------------------------------------
# hwr: offline handwritten single-character recognition engine
# ---------------------------------------------------------------------------
add_library(hwr STATIC
    src/hwr_engine.c
    src/hwr_ort.c
    src/hwr_utils.c
)
add_library(hwr::hwr ALIAS hwr)
target_include_directories(hwr
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(WIN32)
    target_include_directories(hwr SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/onnxruntime/include)
endif()
target_compile_definitions(hwr PRIVATE HWR_DEFAULT_MODEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models/ppocrv6")
target_compile_features(hwr PUBLIC c_std_11)
if(NOT WIN32)
    target_link_libraries(hwr PUBLIC m)
endif()
if(MSVC)
    target_compile_options(hwr PRIVATE /W4)
    target_compile_definitions(hwr PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(hwr PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

# Runtime assets for hwr: ONNX Runtime DLLs and the PP-OCRv6 model/dictionary are copied next to
# the executables (${CMAKE_CURRENT_BINARY_DIR}) so hwr_create() finds them automatically.
if(WIN32)
    configure_file(third_party/onnxruntime/bin/onnxruntime.dll ${CMAKE_CURRENT_BINARY_DIR}/onnxruntime.dll COPYONLY)
    configure_file(third_party/onnxruntime/bin/onnxruntime_providers_shared.dll ${CMAKE_CURRENT_BINARY_DIR}/onnxruntime_providers_shared.dll COPYONLY)
    file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/models/ppocrv6)
    foreach(_hwr_asset ppocrv6_small_rec.onnx dict_v6.txt)
        configure_file(models/ppocrv6/${_hwr_asset} ${CMAKE_CURRENT_BINARY_DIR}/models/ppocrv6/${_hwr_asset} COPYONLY)
    endforeach()
endif()

add_executable(hwr_cli src/hwr_cli.c)
target_link_libraries(hwr_cli PRIVATE hwr)
if(MSVC)
    target_compile_options(hwr_cli PRIVATE /W4)
    target_compile_definitions(hwr_cli PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(hwr_cli PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

add_executable(hwr_quickstart examples/hwr_quickstart.c)
target_link_libraries(hwr_quickstart PRIVATE hwr)
if(MSVC)
    target_compile_options(hwr_quickstart PRIVATE /W4)
    target_compile_definitions(hwr_quickstart PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(hwr_quickstart PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(WIN32)
    add_executable(hwr_gui WIN32 examples/hwr_gui.c)
    target_link_libraries(hwr_gui PRIVATE hwr user32 gdi32 comctl32 shell32)
    target_compile_definitions(hwr_gui PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(hwr_gui PRIVATE /W4)
        target_compile_definitions(hwr_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(hwr_gui PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endif()

if(PINYIN9_BUILD_TESTS)
    add_executable(hwr_tests tests/test_hwr.c)
    target_link_libraries(hwr_tests PRIVATE hwr)
    if(MSVC)
        target_compile_options(hwr_tests PRIVATE /W4)
        target_compile_definitions(hwr_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(hwr_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    add_test(NAME hwr_unit COMMAND hwr_tests)

    add_executable(hwr_bench tests/bench_hwr.c)
    target_link_libraries(hwr_bench PRIVATE hwr)
    if(MSVC)
        target_compile_options(hwr_bench PRIVATE /W4)
        target_compile_definitions(hwr_bench PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(hwr_bench PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()

    if(Python3_Interpreter_FOUND)
        add_test(NAME hwr_cli_integration
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_hwr_cli.py $<TARGET_FILE:hwr_cli>)
    endif()
    if(WIN32)
        add_test(NAME hwr_gui_selftest
                 COMMAND ${CMAKE_COMMAND}
                         -DGUI=$<TARGET_FILE:hwr_gui>
                         -DLOG=${CMAKE_CURRENT_BINARY_DIR}/hwr_gui_selftest.log
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gui_selftest.cmake)
    endif()
endif()

# ---------------------------------------------------------------------------
# asr: offline speech-to-text engine (third-party whisper.cpp + ggml)
# ---------------------------------------------------------------------------
enable_language(CXX)

# Configure the vendored whisper.cpp (v1.9.6, MIT) as a static CPU-only library.
set(WHISPER_BUILD_TESTS OFF CACHE BOOL "whisper.cpp: do not build upstream tests" FORCE)
set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "whisper.cpp: do not build upstream examples" FORCE)
set(WHISPER_BUILD_SERVER OFF CACHE BOOL "whisper.cpp: do not build upstream server" FORCE)
set(WHISPER_BUILD_IS_DEV OFF CACHE BOOL "whisper.cpp: embedded development build" FORCE)
set(WHISPER_ALL_WARNINGS OFF CACHE BOOL "whisper.cpp: keep third-party warnings quiet" FORCE)
set(WHISPER_FATAL_WARNINGS OFF CACHE BOOL "whisper.cpp: no -Werror" FORCE)
set(GGML_ALL_WARNINGS OFF CACHE BOOL "ggml: keep third-party warnings quiet" FORCE)
set(GGML_FATAL_WARNINGS OFF CACHE BOOL "ggml: no -Werror" FORCE)
set(GGML_OPENMP OFF CACHE BOOL "ggml: CPU backend without OpenMP" FORCE)
set(GGML_CCACHE OFF CACHE BOOL "ggml: do not look for ccache" FORCE)
set(GGML_BUILD_TESTS OFF CACHE BOOL "ggml: no tests" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "asr: static libraries" FORCE)
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    # UCRT64 CMake leaves CMAKE_SYSTEM_PROCESSOR empty; ggml needs it to select the x86 CPU backend.
    if(NOT CMAKE_SYSTEM_PROCESSOR)
        set(CMAKE_SYSTEM_PROCESSOR "x86_64")
    endif()
    set(GGML_NATIVE OFF CACHE BOOL "ggml: use explicit x86-64 baseline" FORCE)
    foreach(_asr_simd AVX AVX2 FMA F16C BMI2 SSE42)
        set(GGML_${_asr_simd} ON CACHE BOOL "ggml: enable ${_asr_simd}" FORCE)
    endforeach()
endif()
add_subdirectory(third_party/whisper.cpp EXCLUDE_FROM_ALL)
if(NOT MSVC)
    # Third-party sources are used unmodified; keep their diagnostics out of the project build log.
    foreach(_asr_quiet_target whisper ggml ggml-base ggml-cpu)
        if(TARGET ${_asr_quiet_target})
            target_compile_options(${_asr_quiet_target} PRIVATE -w)
        endif()
    endforeach()
endif()

add_library(asr STATIC
    src/asr_engine.c
    src/asr_wav.c
    src/asr_utils.c
    src/asr_mic.c
)
add_library(asr::asr ALIAS asr)
target_include_directories(asr
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
if(WIN32)
    target_include_directories(asr SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/whisper.cpp/include)
endif()
target_compile_definitions(asr PRIVATE ASR_DEFAULT_MODEL_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models/whisper")
target_compile_features(asr PUBLIC c_std_11)
target_link_libraries(asr PRIVATE whisper)
if(WIN32)
    target_link_libraries(asr PRIVATE winmm)
endif()
if(NOT WIN32)
    target_link_libraries(asr PUBLIC m)
endif()
if(MSVC)
    target_compile_options(asr PRIVATE /W4)
    target_compile_definitions(asr PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(asr PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

# Helper: link C executables against the C++ whisper/ggml static libraries, embedding the C++ runtime.
function(asr_prepare_executable target)
    set_target_properties(${target} PROPERTIES LINKER_LANGUAGE CXX)
    if(MINGW)
        target_link_options(${target} PRIVATE -static)
    endif()
endfunction()

add_executable(asr_cli src/asr_cli.c)
target_link_libraries(asr_cli PRIVATE asr)
if(MSVC)
    target_compile_options(asr_cli PRIVATE /W4)
    target_compile_definitions(asr_cli PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(asr_cli PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()
asr_prepare_executable(asr_cli)

add_executable(asr_quickstart examples/asr_quickstart.c)
target_link_libraries(asr_quickstart PRIVATE asr)
if(MSVC)
    target_compile_options(asr_quickstart PRIVATE /W4)
    target_compile_definitions(asr_quickstart PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(asr_quickstart PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
endif()
asr_prepare_executable(asr_quickstart)

if(WIN32)
    add_executable(asr_gui WIN32 examples/asr_gui.c)
    target_link_libraries(asr_gui PRIVATE asr user32 gdi32 comctl32 shell32 winmm)
    target_compile_definitions(asr_gui PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(asr_gui PRIVATE /W4)
        target_compile_definitions(asr_gui PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(asr_gui PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    asr_prepare_executable(asr_gui)
endif()

if(PINYIN9_BUILD_TESTS)
    add_executable(asr_tests tests/test_asr.c)
    target_link_libraries(asr_tests PRIVATE asr)
    if(MSVC)
        target_compile_options(asr_tests PRIVATE /W4)
        target_compile_definitions(asr_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(asr_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    asr_prepare_executable(asr_tests)
    add_test(NAME asr_unit COMMAND asr_tests)

    add_executable(asr_bench tests/bench_asr.c)
    target_link_libraries(asr_bench PRIVATE asr)
    if(MSVC)
        target_compile_options(asr_bench PRIVATE /W4)
        target_compile_definitions(asr_bench PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(asr_bench PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    asr_prepare_executable(asr_bench)

    if(Python3_Interpreter_FOUND)
        add_test(NAME asr_cli_integration
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_asr_cli.py $<TARGET_FILE:asr_cli>)
    endif()
    if(WIN32)
        add_test(NAME asr_gui_selftest
                 COMMAND ${CMAKE_COMMAND}
                         -DGUI=$<TARGET_FILE:asr_gui>
                         -DLOG=${CMAKE_CURRENT_BINARY_DIR}/asr_gui_selftest.log
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gui_selftest.cmake)
    endif()
endif()

# ---------------------------------------------------------------------------
# tts: text-to-speech output via Windows SAPI 5 (system COM voice)
# ---------------------------------------------------------------------------
add_library(tts STATIC
    src/tts.c
    src/tts_utils.c
)
add_library(tts::tts ALIAS tts)
target_include_directories(tts
    PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_compile_features(tts PUBLIC c_std_11)
if(WIN32)
    target_link_libraries(tts PUBLIC ole32 oleaut32)
endif()
if(MSVC)
    target_compile_options(tts PRIVATE /W4)
    target_compile_definitions(tts PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(tts PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()

if(PINYIN9_BUILD_TESTS)
    add_executable(tts_tests tests/test_tts.c)
    target_link_libraries(tts_tests PRIVATE tts)
    if(MSVC)
        target_compile_options(tts_tests PRIVATE /W4)
        target_compile_definitions(tts_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(tts_tests PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    add_test(NAME tts_unit COMMAND tts_tests)
endif()

# ---------------------------------------------------------------------------
# softkbd: unified virtual soft keyboard (T9 + T26 + handwriting + voice + SAPI TTS)
# ---------------------------------------------------------------------------
if(WIN32)
    add_executable(softkbd WIN32 examples/softkbd.c)
    target_link_libraries(softkbd PRIVATE pinyin9 t26 hwr asr tts user32 gdi32 comctl32 shell32 winmm ole32 oleaut32)
    target_compile_definitions(softkbd PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
    if(MSVC)
        target_compile_options(softkbd PRIVATE /W4)
        target_compile_definitions(softkbd PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(softkbd PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
    asr_prepare_executable(softkbd)
    if(PINYIN9_BUILD_TESTS)
        add_test(NAME softkbd_gui_selftest
                 COMMAND ${CMAKE_COMMAND}
                         -DGUI=$<TARGET_FILE:softkbd>
                         -DLOG=${CMAKE_CURRENT_BINARY_DIR}/softkbd_selftest.log
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_gui_selftest.cmake)
    endif()
endif()

# Runtime assets for asr: demo WAV files and the whisper.cpp ggml model copied next to the executables.
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/audio ${CMAKE_CURRENT_BINARY_DIR}/models/whisper)
foreach(_asr_wav asr_demo weather offline meeting settings china)
    configure_file(audio/${_asr_wav}.wav ${CMAKE_CURRENT_BINARY_DIR}/audio/${_asr_wav}.wav COPYONLY)
endforeach()
configure_file(models/whisper/ggml-small-q5_1.bin ${CMAKE_CURRENT_BINARY_DIR}/models/whisper/ggml-small-q5_1.bin COPYONLY)
