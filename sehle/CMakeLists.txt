SET(SMAA_SOURCES smaa-dict.c smaa-dict.h)
set(GLEW_SOURCES ${PROJECT_SOURCE_DIR}/GL/glew.c)

if(SEHLE_BACKEND_VULKAN)
	set(VK_BACKEND_SOURCES
		vk/vulkan-internal.c vk/vulkan-internal.h
		vk/vulkan-render-pass.c vk/vulkan-render-pass.h
		vk/vulkan-swapchain.c vk/vulkan-swapchain.h
		vk/vulkan-buffer.c vk/vulkan-buffer.h
		vk/vulkan-texture.c vk/vulkan-texture.h
		vk/vulkan-render-target.c vk/vulkan-render-target.h
		vk/vulkan-shader.c vk/vulkan-shader.h
		vk/vulkan-pipeline.c vk/vulkan-pipeline.h
		vk/vulkan-record.c vk/vulkan-record.h
		vk/vulkan-post-process.c vk/vulkan-post-process.h
		vk/vulkan-material.c vk/vulkan-material.h
	)
else()
	set(VK_BACKEND_SOURCES)
endif()

if(NOT HAS_NR)
	set(NR_SOURCES ${PROJECT_SOURCE_DIR}/nr/pixblock.c)
endif()

file(GLOB SHADER_INPUT_FILES
	${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.txt
	${CMAKE_CURRENT_SOURCE_DIR}/shaders/*.glsl
)

set(SHADER_CODE_C ${CMAKE_CURRENT_SOURCE_DIR}/shaders/shaders-code.c)
set(SHADER_CODE_H ${CMAKE_CURRENT_SOURCE_DIR}/shaders/shaders-code.h)
set(SHADER_DICT_C ${CMAKE_CURRENT_SOURCE_DIR}/shaders/shaders-dict.c)
set(SHADER_DICT_H ${CMAKE_CURRENT_SOURCE_DIR}/shaders/shaders-dict.h)

set(SHADER_SOURCES
	${SHADER_CODE_C}
	${SHADER_CODE_H}
	${SHADER_DICT_C}
	${SHADER_DICT_H}
)

foreach(SHADER_FILE ${SHADER_INPUT_FILES})
	get_filename_component(SHADER_NAME ${SHADER_FILE} NAME)
	list(APPEND SHADER_NAMES ${SHADER_NAME})
endforeach()

add_custom_command(
	OUTPUT ${SHADER_SOURCES}
	COMMAND rc666 -data shaders-code -dictionary shaders-dict
		-dictlookupmethod sehle_get_map -dictfreemethod sehle_free_map
		-dir ${CMAKE_CURRENT_SOURCE_DIR}/shaders
		${SHADER_NAMES}
	DEPENDS rc666 ${SHADER_INPUT_FILES}
	WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/shaders
	COMMENT "Compiling inline shaders with rc666"
)

add_custom_target(shader_generation ALL DEPENDS ${SHADER_SOURCES})

# Vulkan shader dictionary: the runtime shaderc compiler resolves the main
# shader sources and their #include'd function libraries from an embedded
# dictionary (same mechanism as the GL shaders).
if(SEHLE_BACKEND_VULKAN)
	file(GLOB VK_SHADER_INPUT_FILES
		${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk/*.txt
		${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk/*.glsl
	)

	set(VK_SHADER_CODE_C ${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk/shaders-vk-code.c)
	set(VK_SHADER_CODE_H ${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk/shaders-vk-code.h)
	set(VK_SHADER_DICT_C ${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk/shaders-vk-dict.c)
	set(VK_SHADER_DICT_H ${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk/shaders-vk-dict.h)

	set(VK_SHADER_SOURCES
		${VK_SHADER_CODE_C}
		${VK_SHADER_CODE_H}
		${VK_SHADER_DICT_C}
		${VK_SHADER_DICT_H}
	)

	foreach(VK_SHADER_FILE ${VK_SHADER_INPUT_FILES})
		get_filename_component(VK_SHADER_NAME ${VK_SHADER_FILE} NAME)
		list(APPEND VK_SHADER_NAMES ${VK_SHADER_NAME})
	endforeach()

	add_custom_command(
		OUTPUT ${VK_SHADER_SOURCES}
		COMMAND rc666 -data shaders-vk-code -dictionary shaders-vk-dict
			-dictlookupmethod sehle_get_vk_map -dictfreemethod sehle_free_vk_map
			-dir ${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk
			${VK_SHADER_NAMES}
		DEPENDS rc666 ${VK_SHADER_INPUT_FILES}
		WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk
		COMMENT "Compiling inline Vulkan shaders with rc666"
	)

	add_custom_target(vk_shader_generation ALL DEPENDS ${VK_SHADER_SOURCES})

	set(VK_BACKEND_SOURCES
		${VK_BACKEND_SOURCES}
		${VK_SHADER_CODE_C}
		${VK_SHADER_DICT_C}
	)
endif()

ADD_LIBRARY(sehle STATIC
	sehle.h

	buffer.c buffer.h
	engine.c engine.h
	geometry.c
	index-buffer.c index-buffer.h
	light-directional.c light-directional.h
	light-point.c light-point.h
	light-spot.c light-spot.h
	light-volume.c light-volume.h
	light.c light.h
	material-control.c material-control.h
	material-depth.c material-depth.h
	material-dns.c material-dns.h
	material-foliage.c material-foliage.h
	material-mirror.c material-mirror.h
	material-occlusion.c material-occlusion.h
	material-reflecting.c material-reflecting.h
	material-terrain.c material-terrain.h
	material-water.c material-water.h
	material.c material.h
	octree.c octree.h
	particle-renderer.c particle-renderer.h
	program-occlusion.c program-occlusion.h
	program-overlay.c program-overlay.h
	program.c program.h
	render-context.c render-context.h
	render-state.c render-state.h
	render-target-deferred.c render-target-deferred.h
	render-target-texture.c render-target-texture.h
	render-target.c render-target.h
	renderable-collection.c renderable-collection.h
	renderable-list.c renderable-list.h
	renderable.c renderable.h
	resource-manager.c resource-manager.h
	resource.c resource.h
	scene-renderer.c scene-renderer.h
	shader.c shader.h
	shaders-dict.h
	sky-renderer.c sky-renderer.h
	smaa-dict.h
	smaa-renderer.c smaa-renderer.h
	stars-renderer.c stars-renderer.h
	static-mesh.c static-mesh.h
	terrain.c terrain.h
	texture-2d.c texture-2d.h
	texture-cubemap.c texture-cubemap.h
	texture.c texture.h
	ui-renderer.c ui-renderer.h
	vertex-array.c vertex-array.h
	vertex-buffer.c vertex-buffer.h
	${VK_BACKEND_SOURCES}
	${GLEW_SOURCES}
    ${SMAA_SOURCES}
	${SHADER_SOURCES}
	${NR_SOURCES})

target_include_directories(sehle PUBLIC
	${CMAKE_SOURCE_DIR}/arikkei
	${CMAKE_SOURCE_DIR}/../arikkei
	${CMAKE_SOURCE_DIR}/az
	${CMAKE_SOURCE_DIR}/../az
	${CMAKE_SOURCE_DIR}/elea
	${CMAKE_SOURCE_DIR}/../elea
	${CMAKE_SOURCE_DIR}/nr
	${CMAKE_SOURCE_DIR}/sehle
	${PROJECT_SOURCE_DIR}
)

add_dependencies(sehle shader_generation)

if(SEHLE_BACKEND_VULKAN)
	target_compile_definitions(sehle PUBLIC SEHLE_VULKAN)
	if(SEHLE_VK_VALIDATION)
		target_compile_definitions(sehle PUBLIC SEHLE_VK_VALIDATION)
	endif()
	find_library(SHADERC_LIBRARY NAMES shaderc_combined PATHS /usr/local/lib /opt/homebrew/lib)
	if(NOT SHADERC_LIBRARY)
		message(FATAL_ERROR "SEHLE_BACKEND_VULKAN requires libshaderc (shaderc_combined)")
	endif()
	find_package(Threads REQUIRED)
	target_link_libraries(sehle PUBLIC Vulkan::Vulkan ${SHADERC_LIBRARY} Threads::Threads c++)
	target_include_directories(sehle PRIVATE
		${CMAKE_CURRENT_SOURCE_DIR}/shaders-vk
		${CMAKE_CURRENT_SOURCE_DIR}/vk
	)
	add_dependencies(sehle vk_shader_generation)
endif()
