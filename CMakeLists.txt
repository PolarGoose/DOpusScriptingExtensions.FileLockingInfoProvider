cmake_minimum_required(VERSION 4.2)

set(CMAKE_WARN_DEPRECATED OFF CACHE BOOL "" FORCE)
set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
set(VCPKG_HOST_TRIPLET "x64-windows-static" CACHE STRING "")
include(FetchContent)
FetchContent_Populate(vcpkg-cmake-integration
                      GIT_REPOSITORY https://github.com/bitmeal/vcpkg-cmake-integration.git
                      GIT_TAG 7adc0b1c8a637dda5c73dc452315e7f6e3193271)
include("${vcpkg-cmake-integration_SOURCE_DIR}/vcpkg.cmake")

project(DOpusScriptingExtensions.FileLockingInfoProvider LANGUAGES C CXX RC)

set(INSTALLER_VERSION "0.0" CACHE STRING "")
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)

find_package(Boost CONFIG REQUIRED COMPONENTS filesystem locale)
find_package(Protobuf CONFIG REQUIRED)
find_package(gRPC CONFIG REQUIRED)
find_package(absl CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)
find_package(doctest CONFIG REQUIRED)

find_program(MIDL_EXECUTABLE midl REQUIRED)
find_program(MSBUILD_EXECUTABLE msbuild REQUIRED)
find_program(POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)

set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(grpc_dir "${generated_dir}/grpc_generated")
file(MAKE_DIRECTORY "${grpc_dir}")

add_library(grpc_generated STATIC src/Shared/FileLockingInfoProvider.proto)
set(proto_generate_args TARGET grpc_generated APPEND_PATH
                        PROTOC_OUT_DIR "${grpc_dir}"
                        IMPORT_DIRS ${Protobuf_INCLUDE_DIRS})
protobuf_generate(${proto_generate_args} LANGUAGE cpp DEPENDENCIES protobuf::protoc)
protobuf_generate(${proto_generate_args} LANGUAGE grpc
                                         GENERATE_EXTENSIONS .grpc.pb.h .grpc.pb.cc
                                         PLUGIN "protoc-gen-grpc=$<TARGET_FILE:gRPC::grpc_cpp_plugin>"
                                         DEPENDENCIES protobuf::protoc gRPC::grpc_cpp_plugin)
target_include_directories(grpc_generated SYSTEM PUBLIC "${generated_dir}")
target_link_libraries(grpc_generated PUBLIC gRPC::grpc++ protobuf::libprotobuf)
target_compile_options(grpc_generated PRIVATE /utf-8 /W0 /wd4996)

add_library(Shared INTERFACE)
target_include_directories(Shared INTERFACE src)
target_link_libraries(Shared INTERFACE grpc_generated
                                       absl::synchronization
                                       Boost::locale
                                       spdlog::spdlog
                                       mpr
                                       ntdll
                                       crypt32
                                       secur32
                                       iphlpapi
                                       rpcrt4)
target_compile_options(Shared INTERFACE /utf-8 /W4 /WX /sdl /external:anglebrackets /wd4702)
target_precompile_headers(Shared INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src/Shared/pch.h")
target_include_directories(Shared INTERFACE "${generated_dir}")
target_compile_definitions(Shared INTERFACE UNICODE _UNICODE
                                            STRICT
                                            WIN32_LEAN_AND_MEAN
                                            NOMINMAX
                                            _ATL_APARTMENT_THREADED
                                            _ATL_NO_AUTOMATIC_NAMESPACE
                                            _ATL_CSTRING_EXPLICIT_CONSTRUCTORS
                                            ATL_NO_ASSERT_ON_DESTROY_NONEXISTENT_WINDOW)

set(comDll_src_dir "${CMAKE_CURRENT_SOURCE_DIR}/src/ComDll")
set(midl_dir "${generated_dir}/midl_generated")
set(midl_sources "${midl_dir}/FileLockingInfoProvider_i.h"
                 "${midl_dir}/FileLockingInfoProvider_i.c"
                 "${midl_dir}/FileLockingInfoProvider.tlb")
add_custom_command(OUTPUT ${midl_sources} VERBATIM COMMENT "Generating FileLockingInfoProvider COM interfaces"
                   COMMAND "${CMAKE_COMMAND}" -E make_directory "${midl_dir}"
                   COMMAND "${MIDL_EXECUTABLE}" /nologo /env x64 /target NT100 /char signed
                           /h FileLockingInfoProvider_i.h /iid FileLockingInfoProvider_i.c
                           /proxy NUL /dlldata NUL /tlb FileLockingInfoProvider.tlb
                           /out "${midl_dir}" "${comDll_src_dir}/FileLockingInfoProvider.idl"
                   DEPENDS "${comDll_src_dir}/FileLockingInfoProvider.idl")
add_library(midl_generated OBJECT ${midl_sources})
target_compile_options(midl_generated PRIVATE /W0)

file(GLOB_RECURSE ComDll_registry_files CONFIGURE_DEPENDS "${comDll_src_dir}/*.rgs")
file(GLOB_RECURSE ComDll_source_files CONFIGURE_DEPENDS "${comDll_src_dir}/*.h"
                                                        "${comDll_src_dir}/*.cpp"
                                                        "${comDll_src_dir}/*.rc"
                                                        "${comDll_src_dir}/*.def")
add_library(ComDll SHARED ${ComDll_source_files} ${ComDll_registry_files})
set_target_properties(ComDll PROPERTIES OUTPUT_NAME "${PROJECT_NAME}.ComDll")
set_source_files_properties("${comDll_src_dir}/FileLockingInfoProvider.rc" PROPERTIES
                            OBJECT_DEPENDS "${midl_dir}/FileLockingInfoProvider.tlb;${ComDll_registry_files}"
                            INCLUDE_DIRECTORIES "${midl_dir}")
target_compile_definitions(ComDll PRIVATE _WINDOWS _USRDLL _WINDLL)
target_link_libraries(ComDll PRIVATE Shared midl_generated)

file(GLOB_RECURSE WindowsService_source_files CONFIGURE_DEPENDS "src/WindowsService/*.h"
                                                                "src/WindowsService/*.cpp"
                                                                "src/WindowsService/*.xml.manifest")
add_executable(WindowsService ${WindowsService_source_files})
set_target_properties(WindowsService PROPERTIES OUTPUT_NAME "${PROJECT_NAME}.WindowsService")
target_link_libraries(WindowsService PRIVATE Shared)

file(GLOB_RECURSE UnitTest_source_files CONFIGURE_DEPENDS "src/UnitTest/*.h"
                                                          "src/UnitTest/*.cpp")
add_executable(UnitTest ${UnitTest_source_files})
target_link_libraries(UnitTest PRIVATE Shared Boost::filesystem doctest::doctest)

set(output_dir "${CMAKE_CURRENT_BINARY_DIR}")
if(CMAKE_CONFIGURATION_TYPES)
  string(APPEND output_dir "/$<CONFIG>")
endif()

set(download_PROCEXP152_script "${CMAKE_CURRENT_SOURCE_DIR}/src/Shared/Download_PROCEXP152.SYS_.ps1")
add_custom_command(OUTPUT "${output_dir}/PROCEXP152.SYS" VERBATIM
                   COMMENT "Downloading and extracting PROCEXP152.SYS"
                   COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}/procexp"
                   COMMAND "${POWERSHELL_EXECUTABLE}" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "${download_PROCEXP152_script}" -BuildDir "${output_dir}/procexp" -OutputDir "${output_dir}"
                   DEPENDS "${download_PROCEXP152_script}")

set(installer_name "${PROJECT_NAME}.Installer")
add_custom_command(OUTPUT "${output_dir}/${installer_name}.msi"
                   USES_TERMINAL VERBATIM COMMENT "Building installer"
                   COMMAND "${MSBUILD_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/src/Installer/Installer.wixproj" /nologo /restore /target:Rebuild /verbosity:minimal /property:Platform=x64 /property:DebugType=None
                           "/property:Configuration=$<CONFIG>"
                           "/property:InstallerVersion=${INSTALLER_VERSION}"
                           "/property:CMAKE_CURRENT_BINARY_DIR=${output_dir}"
                           "/property:OutputName=${installer_name}"
                           "/property:OutputPath=${output_dir}/"
                           "/property:BaseIntermediateOutputPath=${output_dir}/installer_obj/"
                           "/property:IntermediateOutputPath=${output_dir}/installer_obj/"
                   DEPENDS ComDll WindowsService "${output_dir}/PROCEXP152.SYS" src/Installer/Installer.wixproj src/Installer/Package.wxs)
add_custom_target(installer ALL DEPENDS "${output_dir}/${installer_name}.msi")
