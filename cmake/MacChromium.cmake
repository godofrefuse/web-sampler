# Apple Silicon Chromium for page capture. WKWebView still has no
# HTMLMediaElement.captureStream(), so the Mac app embeds the pinned CEF
# build. This file is included only on APPLE. The download stays in the
# build tree.

if(NOT APPLE)
    return()
endif()

set(BUG_CEF_VERSION "154.0.34+g14c5a08+chromium-154.0.8037.98")
set(BUG_CEF_SHA1 "b7081f6609e5edccf07be96b5d7977329fbe1bdf")
set(BUG_CEF_PLATFORM "macosarm64")
set(BUG_CEF_DIRNAME "cef_binary_${BUG_CEF_VERSION}_${BUG_CEF_PLATFORM}_minimal")
set(BUG_CEF_ARCHIVE "${BUG_CEF_DIRNAME}.tar.bz2")
set(BUG_CEF_URL_NAME "${BUG_CEF_ARCHIVE}")
string(REPLACE "+" "%2B" BUG_CEF_URL_NAME "${BUG_CEF_URL_NAME}")
set(BUG_CEF_URL "https://cef-builds.spotifycdn.com/${BUG_CEF_URL_NAME}")
set(BUG_CEF_DOWNLOAD "${CMAKE_BINARY_DIR}/cef/${BUG_CEF_ARCHIVE}")
set(BUG_CEF_ROOT "${CMAKE_BINARY_DIR}/cef/${BUG_CEF_DIRNAME}")

if(NOT EXISTS "${BUG_CEF_ROOT}/include/cef_app.h")
    message(STATUS "Downloading Chromium ${BUG_CEF_VERSION} for Mac page capture")
    file(DOWNLOAD "${BUG_CEF_URL}" "${BUG_CEF_DOWNLOAD}"
        EXPECTED_HASH SHA1=${BUG_CEF_SHA1}
        SHOW_PROGRESS
        STATUS bug_cef_download
        TIMEOUT 600)
    list(GET bug_cef_download 0 bug_cef_download_code)
    if(NOT bug_cef_download_code EQUAL 0)
        list(GET bug_cef_download 1 bug_cef_download_message)
        message(FATAL_ERROR "Chromium download failed: ${bug_cef_download_message}")
    endif()
    file(ARCHIVE_EXTRACT INPUT "${BUG_CEF_DOWNLOAD}" DESTINATION "${CMAKE_BINARY_DIR}/cef")
endif()

if(NOT EXISTS "${BUG_CEF_ROOT}/include/cef_app.h")
    message(FATAL_ERROR "Chromium headers were not found at ${BUG_CEF_ROOT}")
endif()

set(CEF_ROOT "${BUG_CEF_ROOT}")
set(PROJECT_ARCH "arm64")
set(USE_SANDBOX OFF CACHE BOOL "Web Sampler is unsigned, so Chromium runs without the sandbox." FORCE)

list(APPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)
add_subdirectory(${CEF_LIBCEF_DLL_WRAPPER_PATH} ${CMAKE_BINARY_DIR}/libcef_dll_wrapper)

if(TARGET libcef_dll_wrapper)
    set_target_properties(libcef_dll_wrapper PROPERTIES POSITION_INDEPENDENT_CODE ON)
    # CEF builds the wrapper with -Werror. A newer Apple clang can fail that on
    # the bundled sources. Our flag is applied last, so it wins.
    target_compile_options(libcef_dll_wrapper PRIVATE -Wno-error)
endif()

add_library(BugCefSupport STATIC
    Source/mac/ChromiumApp.cpp)
target_include_directories(BugCefSupport PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/mac"
    "${CEF_ROOT}")
target_link_libraries(BugCefSupport PUBLIC libcef_dll_wrapper ${CEF_STANDARD_LIBS})
set_target_properties(BugCefSupport PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON)

target_sources(Bug PRIVATE
    Source/mac/ChromiumBrowser.mm)
target_include_directories(Bug PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/Source"
    "${CMAKE_CURRENT_SOURCE_DIR}/Source/mac"
    "${CEF_ROOT}")
target_link_libraries(Bug PRIVATE BugCefSupport ${CEF_STANDARD_LIBS})
target_link_options(Bug PRIVATE "LINKER:-ObjC")
set_target_properties(Bug PROPERTIES
    CXX_STANDARD 20
    CXX_STANDARD_REQUIRED ON
    OBJCXX_STANDARD 20
    OBJCXX_STANDARD_REQUIRED ON)

set(BUG_CEF_HELPER_PLIST_TEMPLATE "${CMAKE_CURRENT_SOURCE_DIR}/Source/mac/helper-Info.plist.in")
file(READ "${BUG_CEF_HELPER_PLIST_TEMPLATE}" BUG_CEF_HELPER_PLIST_TEXT)

foreach(bug_cef_helper IN ITEMS
        "|BugCefHelper|"
        " (Alerts)|BugCefHelperAlerts|.alerts"
        " (GPU)|BugCefHelperGpu|.gpu"
        " (Plugin)|BugCefHelperPlugin|.plugin"
        " (Renderer)|BugCefHelperRenderer|.renderer")
    string(REPLACE "|" ";" bug_cef_helper "${bug_cef_helper}")
    list(GET bug_cef_helper 0 bug_cef_name_suffix)
    list(GET bug_cef_helper 1 bug_cef_target)
    list(GET bug_cef_helper 2 bug_cef_plist_suffix)
    set(bug_cef_output_name "Web Sampler Helper${bug_cef_name_suffix}")
    string(REPLACE "\${EXECUTABLE_NAME}" "${bug_cef_output_name}" bug_cef_plist "${BUG_CEF_HELPER_PLIST_TEXT}")
    string(REPLACE "\${PRODUCT_NAME}" "${bug_cef_output_name}" bug_cef_plist "${bug_cef_plist}")
    string(REPLACE "\${BUNDLE_ID_SUFFIX}" "${bug_cef_plist_suffix}" bug_cef_plist "${bug_cef_plist}")
    string(REPLACE "\${VERSION_SHORT}" "${PROJECT_VERSION}" bug_cef_plist "${bug_cef_plist}")
    set(bug_cef_plist_path "${CMAKE_CURRENT_BINARY_DIR}/${bug_cef_target}-Info.plist")
    file(WRITE "${bug_cef_plist_path}" "${bug_cef_plist}")

    add_executable(${bug_cef_target} MACOSX_BUNDLE Source/mac/ChromiumHelper.mm)
    target_link_libraries(${bug_cef_target} PRIVATE BugCefSupport ${CEF_STANDARD_LIBS})
    target_link_options(${bug_cef_target} PRIVATE "LINKER:-ObjC")
    set_target_properties(${bug_cef_target} PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${bug_cef_plist_path}"
        OUTPUT_NAME "${bug_cef_output_name}"
        XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY ""
        XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        OBJCXX_STANDARD 20
        OBJCXX_STANDARD_REQUIRED ON)
    add_dependencies(Bug ${bug_cef_target})
    add_custom_command(TARGET Bug POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "$<TARGET_BUNDLE_DIR:${bug_cef_target}>"
                "$<TARGET_BUNDLE_DIR:Bug>/Contents/Frameworks/${bug_cef_output_name}.app"
        VERBATIM)
endforeach()

COPY_MAC_FRAMEWORK(Bug "${CEF_BINARY_DIR_RELEASE}" "$<TARGET_BUNDLE_DIR:Bug>")
