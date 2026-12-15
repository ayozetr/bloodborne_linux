# bbport online module for Yharnam Together's seamless co-op: libbbnetyt.so (docs/YT-COOP.md).
# Yharnam Together's network, NP and shadNet libraries (its shadp2p fork) and its co-op game code,
# copied unchanged into vendor/ by tools/yt_vendor.py, with this port's stand-ins for the rest of
# shadPS4 (include/, then the ones bbnet20 already has) and the module's glue. Loaded instead of
# libbbnet20.so (BB_NET_MODULE) when the co-op is Yharnam Together's. Hidden symbols and
# -Bsymbolic, as bbnet20: its C++ never meets libbbgpu's.

set(YT "${CMAKE_CURRENT_SOURCE_DIR}/vendor")
set(YT_EMU "${YT}/emulator/src")
set(YT_PROTO_OUT "${CMAKE_CURRENT_BINARY_DIR}/proto_gen")
file(MAKE_DIRECTORY "${YT_PROTO_OUT}")
set(YT_PROTOC protobuf::protoc)
if (CMAKE_CROSSCOMPILING)
    find_program(YT_HOST_PROTOC protoc NO_CMAKE_FIND_ROOT_PATH REQUIRED)
    set(YT_PROTOC "${YT_HOST_PROTOC}")
endif()
add_custom_command(
    OUTPUT "${YT_PROTO_OUT}/shadnet.pb.cc" "${YT_PROTO_OUT}/shadnet.pb.h"
    COMMAND ${YT_PROTOC} "--proto_path=${YT}/server/src" "--cpp_out=${YT_PROTO_OUT}"
            "${YT}/server/src/shadnet.proto"
    DEPENDS "${YT}/server/src/shadnet.proto")
add_custom_command(
    OUTPUT "${YT_PROTO_OUT}/coop.pb.cc" "${YT_PROTO_OUT}/coop.pb.h"
    COMMAND ${YT_PROTOC} "--proto_path=${YT}/server/coop" "--cpp_out=${YT_PROTO_OUT}"
            "${YT}/server/coop/coop.proto"
    DEPENDS "${YT}/server/coop/coop.proto")

file(GLOB_RECURSE YT_NET_SOURCES CONFIGURE_DEPENDS ${YT_EMU}/core/libraries/network/*.cpp
    ${YT_EMU}/core/libraries/np/*.cpp ${YT_EMU}/shadnet/*.cpp)
list(FILTER YT_NET_SOURCES EXCLUDE REGEX
    "np_trophy|trophy_ui|np_sns_facebook_dialog|np_profile_dialog/|np_commerce/")
# The co-op code: every core/*.cpp the vendor copy has (it holds only what Yharnam Together's port
# build compiles), the server's shared co-op files and Yharnam Together's port glue (bbcoop/).
file(GLOB YT_COOP_SOURCES CONFIGURE_DEPENDS ${YT_EMU}/core/*.cpp ${YT_EMU}/core/file_format/*.cpp
    ${YT}/server/coop/*.cpp ${YT}/bbport/gpu/bbcoop/*.cpp)
file(GLOB YT_GLUE_SOURCES CONFIGURE_DEPENDS *.cpp)

# The build's revision for the co-op log and the build fingerprint the games and the server compare
# (a different one only warns), refreshed at every build (Yharnam Together's own script).
add_custom_target(bbnetyt_revision
    COMMAND ${CMAKE_COMMAND} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/include/bbcoop_revision.h
            -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR} -P ${YT}/bbport/gpu/bbcoop/revision.cmake
    BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/include/bbcoop_revision.h)
add_library(bbnetyt SHARED ${YT_NET_SOURCES} ${YT_COOP_SOURCES} ${YT_GLUE_SOURCES}
    "${YT_PROTO_OUT}/shadnet.pb.cc" "${YT_PROTO_OUT}/coop.pb.cc")
# Ours first (include/: copies of bbnet20's stand-ins, adapted), then Yharnam Together's tree.
add_dependencies(bbnetyt bbnetyt_revision)
target_include_directories(bbnetyt PRIVATE include "${CMAKE_CURRENT_BINARY_DIR}/include"
    "${YT_EMU}" "${YT}/server" "${YT}/bbport/gpu" "${YT_PROTO_OUT}" . .. ../shim
    ../third_party/imgui ../third_party/httplib)
# The Yharnam Together release vendored (vendor/VENDOR.txt "tag: v1.5.0.5.4"): the version the
# co-op tells a server when no launcher set BB_RELEASE_VERSION (bbnet_glue.cpp).
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/VENDOR.txt" YT_TAG_LINE REGEX "^tag: v")
string(REGEX REPLACE "^tag: v" "" YT_RELEASE "${YT_TAG_LINE}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/VENDOR.txt")
target_compile_definitions(bbnetyt PRIVATE BOOST_ASIO_STANDALONE NDEBUG
    CPPHTTPLIB_OPENSSL_SUPPORT CPPHTTPLIB_ZLIB_SUPPORT BB_YT_RELEASE="${YT_RELEASE}"
    # As Yharnam Together's port build sets them (bbport/gpu/CMakeLists.txt there).
    BLOODBORNE_PARTY_DEATH_ALWAYS=1 BLOODBORNE_PARTY_HUD=1 BLOODBORNE_NATIVE_PORT=1)
target_compile_options(bbnetyt PRIVATE -fvisibility=hidden -fvisibility-inlines-hidden
    -Wno-deprecated-declarations -Wno-missing-field-initializers)
target_link_libraries(bbnetyt PRIVATE nlohmann_json::nlohmann_json protobuf::libprotobuf
    OpenSSL::SSL OpenSSL::Crypto ZLIB::ZLIB "${MINIUPNPC_LIBRARY}" Vulkan::Headers fmt::fmt
    Boost::headers magic_enum::magic_enum Zydis::Zydis bbgpu)
target_include_directories(bbnetyt PRIVATE "${MINIUPNPC_INCLUDE}")
# Loaded low: PS4 code keeps pointers in 40-bit fields, and the co-op code hands the game pointers
# to its own static data (the party list's tags and texts). Yharnam Together loads its libbbgpu.so
# at 0x200000000 for this; this module goes at 0x300000000, under the loader's host-low region
# (0x800000000). bb-probe is not PIE, so ld.so takes the address as its hint.
target_link_options(bbnetyt PRIVATE -Wl,-Bsymbolic -Wl,--exclude-libs,ALL
    -Wl,-Ttext-segment=0x300000000)
set_target_properties(bbnetyt PROPERTIES BUILD_RPATH "\$ORIGIN" INSTALL_RPATH "\$ORIGIN"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
