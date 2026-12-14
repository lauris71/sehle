cmake_minimum_required(VERSION 3.30)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED YES)

PROJECT(sehle)

#if you don't want the full compiler output, remove the following line
SET(CMAKE_VERBOSE_MAKEFILE ON)
SET(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architectures for Mac OS X" FORCE)

find_package(SDL2)
find_package(Doxygen)

# Vulkan backend (migration Phase 1). The OpenGL path keeps compiling when
# Vulkan is absent; enable explicitly with -DSEHLE_BACKEND_VULKAN=ON.
option(SEHLE_BACKEND_VULKAN "Build the experimental Vulkan backend (MoltenVK)" OFF)
option(SEHLE_VK_VALIDATION "Compile in Vulkan validation layer support" OFF)

if(SEHLE_BACKEND_VULKAN)
	# The macOS Vulkan SDK installs to /usr/local (outside the Homebrew prefix).
	# Vulkan_INCLUDE_DIR / Vulkan_LIBRARY may also be set to override.
	list(APPEND CMAKE_PREFIX_PATH /usr/local)
	find_package(Vulkan REQUIRED)
endif()

# arikkei is a drop-in static library, expected either nested (az/arikkei) or as a
# sibling (toplevel_project_dir/arikkei). If the parent project already added it,
# that target is used instead. Linking the arikkei target resolves the library
# location, name (libarikkei/libarikkeid) and per-config subdirectory automatically.
if(NOT TARGET arikkei)
	if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/arikkei/CMakeLists.txt)
		add_subdirectory(arikkei)
	elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../arikkei/CMakeLists.txt)
		# Outside the source tree - needs an explicit binary directory
		add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../arikkei ${CMAKE_BINARY_DIR}/arikkei)
	else()
		message(FATAL_ERROR "arikkei not found - expected at ${CMAKE_CURRENT_SOURCE_DIR}/arikkei or ${CMAKE_CURRENT_SOURCE_DIR}/../arikkei")
	endif()
endif()
if(NOT TARGET az)
	if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/az/CMakeLists.txt)
		add_subdirectory(az)
	elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../az/CMakeLists.txt)
		# Outside the source tree - needs an explicit binary directory
		add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../az ${CMAKE_BINARY_DIR}/az)
	else()
		message(FATAL_ERROR "az not found - expected at ${CMAKE_CURRENT_SOURCE_DIR}/az or ${CMAKE_CURRENT_SOURCE_DIR}/../az")
	endif()
endif()
if(NOT TARGET elea)
	if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/elea/CMakeLists.txt)
		add_subdirectory(elea)
	elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../elea/CMakeLists.txt)
		# Outside the source tree - needs an explicit binary directory
		add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../elea ${CMAKE_BINARY_DIR}/elea)
	else()
		message(FATAL_ERROR "elea not found - expected at ${CMAKE_CURRENT_SOURCE_DIR}/elea or ${CMAKE_CURRENT_SOURCE_DIR}/../elea")
	endif()
endif()
# rc666 is the resource compiler, expected either nested (sehle/rc666) or as a
# sibling (toplevel_project_dir/rc666). If the parent project already added it,
# that target is used instead. The rc666 target in COMMAND/DEPENDS resolves the
# executable location automatically.
if(NOT TARGET rc666)
	if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/rc666/CMakeLists.txt)
		add_subdirectory(rc666)
	elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../rc666/CMakeLists.txt)
		# Outside the source tree - needs an explicit binary directory
		add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../rc666 ${CMAKE_BINARY_DIR}/rc666)
	else()
		message(FATAL_ERROR "rc666 not found - expected at ${CMAKE_CURRENT_SOURCE_DIR}/rc666 or ${CMAKE_CURRENT_SOURCE_DIR}/../rc666")
	endif()
endif()

add_subdirectory(sehle)

if(SDL2_FOUND)
add_subdirectory(tutorial)
endif()

if(DOXYGEN_FOUND)
    configure_file(${PROJECT_SOURCE_DIR}/etc/Doxyfile.in Doxyfile @ONLY )
    add_custom_target(sehle-docs ALL
        Doxygen::doxygen Doxyfile
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        COMMENT "Generating API documentation with Doxygen" VERBATIM
    )
#    install(DIRECTORY ${CMAKE_BINARY_DIR}/doc/ DESTINATION ${CMAKE_INSTALL_DOCDIR} )
#    install(DIRECTORY doc/ DESTINATION ${CMAKE_INSTALL_DOCDIR} )
endif()
