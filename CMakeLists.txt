# libdcp CMake build: the library and its unit tests.
#
# Mirrors the waf build (wscript, src/wscript, test/wscript). The language standard
# and warning set come from the build standard, not from this file.

cmake_minimum_required(VERSION 4.5.1)

# No universal binaries: on Apple the build targets only the arm64 slice.
if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Apple architectures (arm64 only)")
endif()

project(libdcp LANGUAGES C CXX)

# Version as in wscript: the last tag without its "v", plus "devel" when HEAD is not tagged.
execute_process(
    COMMAND git describe --tags --abbrev=0
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE LIBDCP_LAST_TAG
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
execute_process(
    COMMAND git tag --points-at HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE LIBDCP_TAG_AT_HEAD
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
string(REGEX REPLACE "^v" "" LIBDCP_VERSION "${LIBDCP_LAST_TAG}")
if(LIBDCP_TAG_AT_HEAD STREQUAL "")
    set(LIBDCP_VERSION "${LIBDCP_VERSION}devel")
endif()
set(LIBDCP_API_VERSION "1.0")

option(LIBDCP_MPEG2_TRANSCODE "Build the MPEG-2 transcode support (needs FFmpeg)" ON)
option(LIBDCP_TESTS "Build the unit tests" ON)

include(CheckCXXSourceCompiles)
find_package(PkgConfig REQUIRED)

# Apple silicon: compile for the newest chip generation that both this Mac and its
# Apple clang know. A Mac with an M5 gets apple-m5. Set LIBDCP_MCPU to override it.
set(LIBDCP_MCPU "" CACHE STRING "Apple CPU for -mcpu, for example apple-m5; empty detects it from this Mac")
if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64")
    execute_process(
        COMMAND sysctl -n machdep.cpu.brand_string
        OUTPUT_VARIABLE LIBDCP_CPU_BRAND
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    string(REGEX MATCH "M([0-9]+)" _ "${LIBDCP_CPU_BRAND}")
    if(CMAKE_MATCH_1 AND LIBDCP_MCPU STREQUAL "")
        set(LIBDCP_CHIP_GEN ${CMAKE_MATCH_1})
        execute_process(
            COMMAND ${CMAKE_CXX_COMPILER} -mcpu=help
            OUTPUT_VARIABLE LIBDCP_CPU_HELP
            ERROR_VARIABLE LIBDCP_CPU_HELP
        )
        foreach(gen RANGE ${LIBDCP_CHIP_GEN} 1 -1)
            if(LIBDCP_MCPU STREQUAL "" AND LIBDCP_CPU_HELP MATCHES "apple-m${gen}")
                set(LIBDCP_MCPU "apple-m${gen}")
            endif()
        endforeach()
    endif()
    if(NOT LIBDCP_MCPU STREQUAL "")
        add_compile_options(-mcpu=${LIBDCP_MCPU})
        message(STATUS "libdcp: chip ${LIBDCP_CPU_BRAND}, compiling for -mcpu=${LIBDCP_MCPU}")
    endif()
    cmake_host_system_information(RESULT LIBDCP_MEM_MB QUERY TOTAL_PHYSICAL_MEMORY)
    message(STATUS "libdcp: ${LIBDCP_MEM_MB} MiB RAM, ${LIBDCP_CPU_BRAND}")
endif()

# Dependencies, as in the wscript configure step.
pkg_check_modules(OPENSSL REQUIRED IMPORTED_TARGET openssl)
# libxml++ 5 is probed first, then 4.0, as in the wscript (try_xmlpp_api).
pkg_check_modules(XMLPP IMPORTED_TARGET libxml++-5.0)
if(NOT XMLPP_FOUND)
    pkg_check_modules(XMLPP REQUIRED IMPORTED_TARGET libxml++-4.0)
endif()
pkg_check_modules(XMLSEC1 REQUIRED IMPORTED_TARGET xmlsec1-openssl)
pkg_check_modules(OPENJPEG REQUIRED IMPORTED_TARGET libopenjp2>=2.5.0)
pkg_check_modules(ASDCPLIB REQUIRED IMPORTED_TARGET libasdcp-dcpomatic>=0.1.3)
pkg_check_modules(CXML REQUIRED IMPORTED_TARGET libcxml>=0.17.0)
pkg_check_modules(XERCES REQUIRED IMPORTED_TARGET xerces-c)
pkg_check_modules(SNDFILE IMPORTED_TARGET sndfile)
pkg_check_modules(FMT REQUIRED IMPORTED_TARGET fmt)
pkg_check_modules(HARU IMPORTED_TARGET libharu)

find_package(Boost 1.61 REQUIRED COMPONENTS filesystem date_time system)
if(LIBDCP_TESTS)
    find_package(Boost 1.61 REQUIRED COMPONENTS unit_test_framework)
endif()

set(LIBDCP_FFMPEG_TARGETS "")
if(LIBDCP_MPEG2_TRANSCODE)
    pkg_check_modules(AVCODEC REQUIRED IMPORTED_TARGET libavcodec)
    pkg_check_modules(AVUTIL REQUIRED IMPORTED_TARGET libavutil)
    pkg_check_modules(SWRESAMPLE REQUIRED IMPORTED_TARGET libswresample)
    set(LIBDCP_FFMPEG_TARGETS PkgConfig::AVCODEC PkgConfig::AVUTIL PkgConfig::SWRESAMPLE)
endif()

# Configure-time checks, as in the wscript: each defines one macro when it passes.
set(LIBDCP_DEFINES "")
set(CMAKE_REQUIRED_INCLUDES ${OPENSSL_INCLUDE_DIRS} ${OPENJPEG_INCLUDE_DIRS} ${XMLPP_INCLUDE_DIRS} ${FMT_INCLUDE_DIRS})
set(CMAKE_REQUIRED_LIBRARIES PkgConfig::OPENSSL)

check_cxx_source_compiles("
#include <openssl/x509.h>
int main() { X509_STORE* s; X509_STORE_set_flags(s, X509_V_FLAG_NO_CHECK_TIME); return 0; }
" LIBDCP_HAVE_NO_CHECK_TIME)
if(LIBDCP_HAVE_NO_CHECK_TIME)
    list(APPEND LIBDCP_DEFINES LIBDCP_HAVE_NO_CHECK_TIME)
endif()

check_cxx_source_compiles("
#include <openssl/x509.h>
int main() { ASN1_STRING* foo = X509_NAME_ENTRY_get_data(nullptr); return foo == nullptr; }
" LIBDCP_OPENSSL_IS_NOT_CONST_CORRECT)
if(LIBDCP_OPENSSL_IS_NOT_CONST_CORRECT)
    list(APPEND LIBDCP_DEFINES LIBDCP_OPENSSL_IS_NOT_CONST_CORRECT)
endif()

check_cxx_source_compiles("
#include <openssl/x509.h>
int main() { ASN1_TIME_to_tm(nullptr, nullptr); return 0; }
" LIBDCP_HAVE_ASN1_TIME_TO_TM)
if(LIBDCP_HAVE_ASN1_TIME_TO_TM)
    list(APPEND LIBDCP_DEFINES LIBDCP_HAVE_ASN1_TIME_TO_TM)
endif()

check_cxx_source_compiles("
#include <openjpeg.h>
int main() { opj_cparameters_t p; p.numgbits = 2; return 0; }
" LIBDCP_HAVE_NUMGBITS)
if(LIBDCP_HAVE_NUMGBITS)
    list(APPEND LIBDCP_DEFINES LIBDCP_HAVE_NUMGBITS)
endif()

# libxml++ 5 is a different API: define the macro from the version that was found.
if(XMLPP_VERSION VERSION_GREATER_EQUAL "5.0")
    list(APPEND LIBDCP_DEFINES LIBDCP_XMLPP_5)
endif()

if(HARU_FOUND)
    list(APPEND LIBDCP_DEFINES LIBDCP_HAVE_HARU)
endif()

if(LIBDCP_MPEG2_TRANSCODE)
    list(APPEND LIBDCP_DEFINES LIBDCP_MPEG2_TRANSCODE)
endif()

if(APPLE)
    list(APPEND LIBDCP_DEFINES LIBDCP_OSX)
elseif(UNIX)
    list(APPEND LIBDCP_DEFINES LIBDCP_LINUX)
endif()

# version.cc: the waf build writes it into the source tree; here it is generated in the build tree.
execute_process(
    COMMAND git log -1 --abbrev=10 --format=%h HEAD
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    OUTPUT_VARIABLE LIBDCP_GIT_COMMIT
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
if(LIBDCP_GIT_COMMIT STREQUAL "")
    set(LIBDCP_GIT_COMMIT "release")
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(LIBDCP_BUILT_WITH_DEBUG "true")
else()
    set(LIBDCP_BUILT_WITH_DEBUG "false")
endif()
set(LIBDCP_VERSION_CC "${CMAKE_BINARY_DIR}/generated/version.cc")
file(WRITE ${LIBDCP_VERSION_CC}
"#include \"version.h\"
char const * dcp::git_commit = \"${LIBDCP_GIT_COMMIT}\";
char const * dcp::version = \"${LIBDCP_VERSION}\";
bool const dcp::built_with_debug = ${LIBDCP_BUILT_WITH_DEBUG};
")

set(LIBDCP_SOURCES
    src/array_data.cc
    src/asset.cc
    src/asset_factory.cc
    src/asset_map.cc
    src/asset_writer.cc
    src/atmos_asset.cc
    src/atmos_asset_writer.cc
    src/bitstream.cc
    src/certificate.cc
    src/certificate_chain.cc
    src/chromaticity.cc
    src/colour_conversion.cc
    src/combine.cc
    src/content_kind.cc
    src/cpl.cc
    src/data.cc
    src/dcp.cc
    src/dcp_time.cc
    src/decrypted_kdm.cc
    src/decrypted_kdm_key.cc
    src/encrypted_kdm.cc
    src/exceptions.cc
    src/extension_metadata.cc
    src/file.cc
    src/filesystem.cc
    src/font_asset.cc
    src/fsk.cc
    src/gamma_transfer_function.cc
    src/h_align.cc
    src/html_formatter.cc
    src/identity_transfer_function.cc
    src/interop_load_font_node.cc
    src/interop_text_asset.cc
    src/j2k_picture_asset.cc
    src/j2k_picture_asset_writer.cc
    src/j2k_transcode.cc
    src/key.cc
    src/language_tag.cc
    src/load_variable_z.cc
    src/local_time.cc
    src/locale_convert.cc
    src/main_sound_configuration.cc
    src/mca_sub_descriptor.cc
    src/metadata.cc
    src/modified_gamma_transfer_function.cc
    src/mono_j2k_picture_asset.cc
    src/mono_j2k_picture_asset_writer.cc
    src/mono_j2k_picture_frame.cc
    src/mono_mpeg2_picture_asset.cc
    src/mono_mpeg2_picture_asset_writer.cc
    src/mono_mpeg2_picture_frame.cc
    src/mpeg2_picture_asset.cc
    src/mpeg2_picture_asset_writer.cc
    src/mxf.cc
    src/name_format.cc
    src/object.cc
    src/openjpeg_image.cc
    src/picture_asset.cc
    src/pkl.cc
    src/profile.cc
    src/rating.cc
    src/raw_convert.cc
    src/reel.cc
    src/reel_asset.cc
    src/reel_atmos_asset.cc
    src/reel_file_asset.cc
    src/reel_interop_text_asset.cc
    src/reel_markers_asset.cc
    src/reel_mono_picture_asset.cc
    src/reel_picture_asset.cc
    src/reel_smpte_text_asset.cc
    src/reel_sound_asset.cc
    src/reel_stereo_picture_asset.cc
    src/reel_text_asset.cc
    src/ref.cc
    src/rgb_xyz.cc
    src/ruby.cc
    src/s_gamut3_transfer_function.cc
    src/search.cc
    src/smpte_load_font_node.cc
    src/smpte_text_asset.cc
    src/sound_asset.cc
    src/sound_asset_writer.cc
    src/sound_frame.cc
    src/stereo_j2k_picture_asset.cc
    src/stereo_j2k_picture_asset_writer.cc
    src/stereo_j2k_picture_frame.cc
    src/text_asset.cc
    src/text_asset_internal.cc
    src/text.cc
    src/text_formatter.cc
    src/text_image.cc
    src/subtitle_standard.cc
    src/text_string.cc
    src/transfer_function.cc
    src/types.cc
    src/utc_offset.cc
    src/util.cc
    src/v_align.cc
    src/verify.cc
    src/verify_j2k.cc
    src/verify_report.cc
    ${LIBDCP_VERSION_CC}
)

if(LIBDCP_MPEG2_TRANSCODE)
    list(APPEND LIBDCP_SOURCES src/ffmpeg_image.cc src/mpeg2_transcode.cc)
endif()

if(HARU_FOUND)
    list(APPEND LIBDCP_SOURCES src/pdf_formatter.cc)
endif()

add_library(dcp${LIBDCP_API_VERSION} SHARED ${LIBDCP_SOURCES})
set_target_properties(dcp${LIBDCP_API_VERSION} PROPERTIES
    OUTPUT_NAME dcp-${LIBDCP_API_VERSION}
    VERSION ${LIBDCP_VERSION}
    SOVERSION ${LIBDCP_API_VERSION}
)
target_include_directories(dcp${LIBDCP_API_VERSION} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)
target_compile_definitions(dcp${LIBDCP_API_VERSION} PUBLIC ${LIBDCP_DEFINES})
target_link_libraries(dcp${LIBDCP_API_VERSION} PUBLIC
    Boost::filesystem
    Boost::date_time
    Boost::system
    PkgConfig::OPENSSL
    PkgConfig::XMLPP
    PkgConfig::XMLSEC1
    PkgConfig::OPENJPEG
    PkgConfig::ASDCPLIB
    PkgConfig::CXML
    PkgConfig::XERCES
    PkgConfig::FMT
    ${LIBDCP_FFMPEG_TARGETS}
)
if(SNDFILE_FOUND)
    target_link_libraries(dcp${LIBDCP_API_VERSION} PUBLIC PkgConfig::SNDFILE)
endif()
if(HARU_FOUND)
    target_link_libraries(dcp${LIBDCP_API_VERSION} PUBLIC PkgConfig::HARU)
endif()

if(LIBDCP_TESTS)
    enable_testing()

    set(LIBDCP_TEST_SOURCES
        test/asset_test.cc
        test/atmos_test.cc
        test/can_be_read_test.cc
        test/certificates_test.cc
        test/colour_test.cc
        test/colour_conversion_test.cc
        test/combine_test.cc
        test/cpl_test.cc
        test/cpl_metadata_test.cc
        test/cpl_sar_test.cc
        test/cpl_summary_test.cc
        test/cpl_ratings_test.cc
        test/dcp_font_test.cc
        test/dcp_test.cc
        test/dcp_time_test.cc
        test/decryption_test.cc
        test/effect_test.cc
        test/encryption_test.cc
        test/exception_test.cc
        test/filesystem_test.cc
        test/fraction_test.cc
        test/frame_info_hash_test.cc
        test/gamma_transfer_function_test.cc
        test/h_align_test.cc
        test/interop_load_font_test.cc
        test/interop_subtitle_test.cc
        test/load_variable_z_test.cc
        test/local_time_test.cc
        test/long_filenames_test.cc
        test/make_digest_test.cc
        test/markers_test.cc
        test/mca_test.cc
        test/kdm_test.cc
        test/key_test.cc
        test/language_tag_test.cc
        test/raw_convert_test.cc
        test/read_dcp_test.cc
        test/read_change_write_test.cc
        test/reel_asset_test.cc
        test/recovery_test.cc
        test/rgb_xyz_test.cc
        test/round_trip_test.cc
        test/scope_guard_test.cc
        test/search_test.cc
        test/shared_subtitle_test.cc
        test/smpte_load_font_test.cc
        test/smpte_subtitle_test.cc
        test/sound_asset_writer_test.cc
        test/sound_frame_test.cc
        test/stream_operators.cc
        test/sync_test.cc
        test/test.cc
        test/util_test.cc
        test/utf8_test.cc
        test/v_align_test.cc
        test/verify_test.cc
        test/verify_vf_test.cc
        test/verify_report_test.cc
    )
    if(LIBDCP_MPEG2_TRANSCODE)
        list(APPEND LIBDCP_TEST_SOURCES
            test/mono_mpeg2_picture_read_test.cc
            test/mono_mpeg2_picture_write_test.cc
        )
    endif()

    add_executable(tests ${LIBDCP_TEST_SOURCES})
    target_include_directories(tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/test)
    target_link_libraries(tests PRIVATE dcp${LIBDCP_API_VERSION} Boost::unit_test_framework)

    # The unit tests need the private test data (../libdcp-test-private_v1.12.x); see run/tests.
    file(STRINGS ${CMAKE_SOURCE_DIR}/run/private-data-dir LIBDCP_PRIVATE_DATA_DIR)
    add_test(NAME libdcp_unit_tests COMMAND tests -- ${CMAKE_SOURCE_DIR}/../${LIBDCP_PRIVATE_DATA_DIR})
    set_tests_properties(libdcp_unit_tests PROPERTIES ENVIRONMENT "LIBDCP_RESOURCES=${CMAKE_SOURCE_DIR}")
endif()
