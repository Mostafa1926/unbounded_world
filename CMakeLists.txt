cmake_minimum_required(VERSION 3.10)
project(unbounded_world LANGUAGES C CXX)

find_package(OpenGL REQUIRED)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

add_subdirectory(external)

add_executable(unbounded_world
	unbounded/unbounded.cpp
	unbounded/render/shader.cpp
)

target_include_directories(unbounded_world PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/external/glfw-3.1.2/include"
	"${CMAKE_CURRENT_SOURCE_DIR}/external/glm-0.9.7.1"
	"${CMAKE_CURRENT_SOURCE_DIR}/external/glad-3.3/include"
	"${CMAKE_CURRENT_SOURCE_DIR}/external/tinygltf-2.9.3"
	"${CMAKE_CURRENT_SOURCE_DIR}/unbounded"
)

target_link_libraries(unbounded_world
	${OPENGL_LIBRARY}
	glfw
	glad
)