SET(SMAA_SOURCES smaa-dict.c smaa-dict.h)
set(GLEW_SOURCES ${PROJECT_SOURCE_DIR}/GL/glew.c)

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
