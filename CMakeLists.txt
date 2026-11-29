cmake_minimum_required(VERSION 3.25)

# No framework: plain C++ core + custom OpenGL UI, VST3 via the Steinberg SDK (MIT), CLAP via
# the header-only CLAP SDK (MIT). Dependencies are fetched at configure time.

set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version (std::filesystem)")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES "" OFF)
option(SMTG_ENABLE_VST3_HOSTING_EXAMPLES "" OFF)
option(SMTG_ENABLE_VSTGUI_SUPPORT "" OFF)
option(SMTG_CREATE_PLUGIN_LINK "" OFF)
option(SMTG_RUN_VST_VALIDATOR "Run the Steinberg validator on the built plug-in" ON)
option(MODERNSPIRAL_AU "Build the AUv2 wrapper (macOS, Xcode generator)" OFF)

if(APPLE)
    project(ModernSpiral VERSION 2.0.0 LANGUAGES C CXX OBJCXX)
else()
    project(ModernSpiral VERSION 2.0.0 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

include(FetchContent)
FetchContent_Declare(vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG        v3.8.0_build_66
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES base cmake pluginterfaces public.sdk)
FetchContent_Declare(clap
    GIT_REPOSITORY https://github.com/free-audio/clap.git
    GIT_TAG        1.2.6
    GIT_SHALLOW    TRUE)
FetchContent_Declare(stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        6b5799bae8a1fe3792691ef4b72ae26434c3e799)
FetchContent_Declare(inter
    URL https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(clap)
FetchContent_GetProperties(stb)
if(NOT stb_POPULATED)
    FetchContent_Populate(stb)
endif()
FetchContent_GetProperties(inter)
if(NOT inter_POPULATED)
    FetchContent_Populate(inter)
endif()

# ---- embedded Inter font ----------------------------------------------------------------
function(find_inter out name)
    file(GLOB_RECURSE hits "${inter_SOURCE_DIR}/*/${name}" "${inter_SOURCE_DIR}/${name}")
    list(FILTER hits EXCLUDE REGEX "[Dd]isplay")
    if(NOT hits)
        message(FATAL_ERROR "Inter font file ${name} not found in ${inter_SOURCE_DIR}")
    endif()
    list(GET hits 0 first)
    set(${out} "${first}" PARENT_SCOPE)
endfunction()
find_inter(INTER_REGULAR "Inter-Regular.ttf")
find_inter(INTER_SEMIBOLD "Inter-SemiBold.ttf")
find_inter(INTER_BOLD "Inter-Bold.ttf")
find_inter(INTER_BLACK "Inter-Black.ttf")
set(FONTS_CPP "${CMAKE_BINARY_DIR}/generated/EmbeddedFonts.cpp")
add_custom_command(OUTPUT "${FONTS_CPP}"
    COMMAND ${CMAKE_COMMAND} -DOUT=${FONTS_CPP} -DREGULAR=${INTER_REGULAR} -DSEMIBOLD=${INTER_SEMIBOLD} -DBOLD=${INTER_BOLD} -DBLACK=${INTER_BLACK}
            -P "${CMAKE_SOURCE_DIR}/cmake/EmbedFonts.cmake"
    DEPENDS "${CMAKE_SOURCE_DIR}/cmake/EmbedFonts.cmake" ${INTER_REGULAR} ${INTER_SEMIBOLD} ${INTER_BOLD} ${INTER_BLACK}
    COMMENT "Embedding Inter font")

# ---- shared static library: core + UI + platform ------------------------------------------
add_library(spiral_core STATIC
    src/core/ColourScience.cpp
    src/core/Analyzer.cpp)
target_include_directories(spiral_core PUBLIC src)
if(MSVC)
    set(SPIRAL_WARNINGS /W4 /permissive- /wd4100)
else()
    set(SPIRAL_WARNINGS -Wall -Wextra -Wno-unused-parameter)
endif()
target_compile_options(spiral_core PRIVATE ${SPIRAL_WARNINGS})

add_library(spiral_ui STATIC
    src/ui/GL.cpp
    src/ui/Renderer.cpp
    src/ui/SpiralPass.cpp
    src/ui/Editor.cpp
    src/platform/PlatformViewWin32.cpp
    src/platform/PlatformViewX11.cpp
    src/platform/PlatformViewStub.cpp
    "${FONTS_CPP}")
target_include_directories(spiral_ui PRIVATE "${stb_SOURCE_DIR}")
target_compile_options(spiral_ui PRIVATE ${SPIRAL_WARNINGS})
target_link_libraries(spiral_ui PUBLIC spiral_core)
if(WIN32)
    target_link_libraries(spiral_ui PUBLIC opengl32 user32 gdi32)
    target_compile_definitions(spiral_ui PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
elseif(APPLE)
    target_link_libraries(spiral_ui PUBLIC "-framework Cocoa" "-framework OpenGL")
    target_compile_definitions(spiral_ui PUBLIC GL_SILENCE_DEPRECATION)
else()
    find_package(X11 REQUIRED)
    find_package(OpenGL REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(spiral_ui PUBLIC X11::X11 OpenGL::GL Threads::Threads ${CMAKE_DL_LIBS})
endif()

# macOS view: compiled into each plug-in binary with a unique Objective-C class suffix.
function(spiral_add_cocoa_view target suffix)
    if(APPLE)
        set(stub "${CMAKE_BINARY_DIR}/generated/CocoaView_${suffix}.mm")
        file(WRITE "${stub}" "#define MS_OBJC_SUFFIX ${suffix}_${PROJECT_VERSION_MAJOR}_${PROJECT_VERSION_MINOR}
#include \"${CMAKE_SOURCE_DIR}/src/platform/PlatformViewCocoa.mm\"
")
        target_sources(${target} PRIVATE "${stub}")
        target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src/platform")
        target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-Wno-deprecated-declarations>)
    endif()
endfunction()

# ---- VST3 -------------------------------------------------------------------------------
FetchContent_GetProperties(vst3sdk)
if(NOT vst3sdk_POPULATED)
    FetchContent_Populate(vst3sdk)
endif()
if(APPLE AND MODERNSPIRAL_AU)
    FetchContent_Declare(audiounitsdk
        GIT_REPOSITORY https://github.com/apple/AudioUnitSDK.git
        GIT_TAG        AudioUnitSDK-1.3.0
        GIT_SHALLOW    TRUE)
    FetchContent_GetProperties(audiounitsdk)
    if(NOT audiounitsdk_POPULATED)
        FetchContent_Populate(audiounitsdk)
    endif()
    set(SMTG_AUDIOUNIT_SDK_PATH "${audiounitsdk_SOURCE_DIR}" CACHE PATH "AudioUnit SDK" FORCE)
endif()
set(SMTG_VSTGUI_ROOT "${vst3sdk_SOURCE_DIR}")
add_subdirectory(${vst3sdk_SOURCE_DIR} ${PROJECT_BINARY_DIR}/vst3sdk EXCLUDE_FROM_ALL)
smtg_enable_vst3_sdk()

smtg_add_vst3plugin(ModernSpiral
    src/vst3/Vst3Plugin.cpp
    ${vst3sdk_SOURCE_DIR}/public.sdk/source/vst/vstsinglecomponenteffect.cpp)
target_link_libraries(ModernSpiral PRIVATE sdk spiral_ui)
spiral_add_cocoa_view(ModernSpiral VST3)
if(SMTG_MAC)
    smtg_target_set_bundle(ModernSpiral BUNDLE_IDENTIFIER com.modernspiral.spiral COMPANY_NAME "ModernSpiral")
endif()

# ---- AUv2 (macOS): Steinberg's AU wrapper around the VST3 ----------------------------------
if(APPLE AND XCODE AND MODERNSPIRAL_AU AND SMTG_ENABLE_AUV2_BUILDS)
    list(APPEND CMAKE_MODULE_PATH "${vst3sdk_SOURCE_DIR}/cmake/modules")
    include(SMTG_AddVST3AuV2)
    smtg_target_add_auv2(ModernSpiral_AU
        BUNDLE_NAME ModernSpiral
        BUNDLE_IDENTIFIER com.modernspiral.spiral.audiounit
        INFO_PLIST_TEMPLATE ${CMAKE_SOURCE_DIR}/resources/au-info.plist
        VST3_PLUGIN_TARGET ModernSpiral)
endif()

# ---- CLAP -------------------------------------------------------------------------------
add_library(ModernSpiral_CLAP MODULE src/clap/ClapPlugin.cpp)
target_link_libraries(ModernSpiral_CLAP PRIVATE clap spiral_ui)
spiral_add_cocoa_view(ModernSpiral_CLAP CLAP)
set_target_properties(ModernSpiral_CLAP PROPERTIES OUTPUT_NAME "Modern Spiral" PREFIX "" SUFFIX ".clap"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/CLAP")
if(APPLE)
    set_target_properties(ModernSpiral_CLAP PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION clap
        MACOSX_BUNDLE_GUI_IDENTIFIER com.modernspiral.spiral.clap)
endif()

# ---- tests ------------------------------------------------------------------------------
enable_testing()
add_executable(PassthroughTest tests/PassthroughTest.cpp)
target_link_libraries(PassthroughTest PRIVATE spiral_core)
target_compile_definitions(PassthroughTest PRIVATE MS_TEST=1)
add_test(NAME passthrough COMMAND PassthroughTest)
