cmake_minimum_required(VERSION 3.15)

set(FSR_UNITY_PLUGIN "fsrapi_unity_plugin")
file(GLOB backend
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_dx11.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_dx11.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_dx12.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_dx12.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_vk.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device_vk.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/dllloader.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/dllloader.cpp
)

file(GLOB src
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsrunityplugin.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsrunityplugin.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/device.cpp
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsrapi.h
${CMAKE_CURRENT_SOURCE_DIR}/../../../src/fsrapi.cpp
)

add_library(${FSR_UNITY_PLUGIN} SHARED ${src} ${backend})

set(FSR_BACKEND_DEF "FSR_BACKEND_ALL")
target_link_libraries(${FSR_UNITY_PLUGIN} PRIVATE dxguid)
find_package(Vulkan REQUIRED)
target_link_libraries(${FSR_UNITY_PLUGIN} PRIVATE Vulkan::Vulkan)

set(FSR_VERSION_DEF "FSR_API")
set(FSR_API_INCLUDE_DIR "include")
set(FSR_API_LIB_DIR "bin")
if(DX12)
	install(FILES
	"${FSR_API_LIB_DIR}/amd_fidelityfx_upscaler_dx12.dll"
	DESTINATION ${CMAKE_SOURCE_DIR}/../unity_src/com.amd.fsr/RunTime/Bin
	)
endif()
if(VK)
	install(FILES
	"${FSR_API_LIB_DIR}/amd_fidelityfx_upscaler_vk.dll"
	DESTINATION ${CMAKE_SOURCE_DIR}/../unity_src/com.amd.fsr/RunTime/Bin
	)
endif()

target_include_directories(${FSR_UNITY_PLUGIN} PRIVATE 
${UNITY_PLUGINAPI_INCLUDE_DIR}
${FSR_API_INCLUDE_DIR}
)

target_compile_definitions(${FSR_UNITY_PLUGIN} PRIVATE
${FSR_BACKEND_DEF} ${FSR_VERSION_DEF}
)

add_custom_command(TARGET ${FSR_UNITY_PLUGIN} POST_BUILD
COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:${FSR_UNITY_PLUGIN}> ${CMAKE_SOURCE_DIR}/../unity_src/com.amd.fsr/RunTime/Bin
)