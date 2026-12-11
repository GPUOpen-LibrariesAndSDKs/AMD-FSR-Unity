cmake_minimum_required(VERSION 3.15)

set(FSR_UNITY_PLUGIN "fsr2_unity_plugin")
file(GLOB backend
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_dx11.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_dx11.cpp
)

file(GLOB src
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsrunityplugin.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsrunityplugin.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsr2.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsr2.cpp
)

add_library(${FSR_UNITY_PLUGIN} SHARED ${src} ${backend})

set(FSR_BACKEND_DEF "FSR_BACKEND_DX11")
target_link_libraries(${FSR_UNITY_PLUGIN} PRIVATE dxguid)

set(FSR_VERSION_DEF "FSR_2")
set(FSR_API_INCLUDE_DIR "include")
set(FSR_API_LIB_DIR "bin")
target_link_libraries(${FSR_UNITY_PLUGIN} PRIVATE
debug "ffx_fsr2_api_x64d"
debug "ffx_fsr2_api_dx11_x64d"
optimized "ffx_fsr2_api_x64"
optimized "ffx_fsr2_api_dx11_x64"
)
install(FILES
"${FSR_API_LIB_DIR}/ffx_fsr2_api_x64d.dll"
"${FSR_API_LIB_DIR}/ffx_fsr2_api_dx11_x64d.dll"
DESTINATION ${CMAKE_SOURCE_DIR}/../unity_src/com.amd.fsr/RunTime/Bin
CONFIGURATIONS Debug
)
install(FILES
"${FSR_API_LIB_DIR}/ffx_fsr2_api_x64.dll"
"${FSR_API_LIB_DIR}/ffx_fsr2_api_dx11_x64.dll"
DESTINATION ${CMAKE_SOURCE_DIR}/../unity_src/com.amd.fsr/RunTime/Bin
CONFIGURATIONS Release
)

target_include_directories(${FSR_UNITY_PLUGIN} PRIVATE 
${UNITY_PLUGINAPI_INCLUDE_DIR}
${FSR_API_INCLUDE_DIR}
)

target_link_directories(${FSR_UNITY_PLUGIN} PRIVATE
${FSR_API_LIB_DIR}
)

target_compile_definitions(${FSR_UNITY_PLUGIN} PRIVATE
${FSR_BACKEND_DEF} ${FSR_VERSION_DEF}
)

add_custom_command(TARGET ${FSR_UNITY_PLUGIN} POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${FSR_UNITY_PLUGIN}> ${CMAKE_SOURCE_DIR}/../unity_src/com.amd.fsr/RunTime/Bin
)