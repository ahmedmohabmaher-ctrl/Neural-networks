cmake_minimum_required(VERSION 3.20)
project(NEURAL_ARENA LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Core Graphics & Model Packages (via vcpkg)
find_package(OpenGL REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glad CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(imgui CONFIG REQUIRED)
find_package(assimp CONFIG REQUIRED)
find_path(STB_INCLUDE_DIRS "stb_image.h")

# Optional Networking / JSON Packages (linked automatically if installed)
find_package(nlohmann_json CONFIG QUIET)
find_package(CURL QUIET)

# Automatically collect all .cpp sources under src/ (main.cpp, NexusAI.cpp, VoiceSystem.cpp, etc.)
file(GLOB_RECURSE NEURAL_ARENA_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/src/*.cpp"
)

add_executable(NEURAL_ARENA ${NEURAL_ARENA_SOURCES})

target_include_directories(NEURAL_ARENA PRIVATE
    "${CMAKE_SOURCE_DIR}/include"
)

if(STB_INCLUDE_DIRS)
    target_include_directories(NEURAL_ARENA PRIVATE ${STB_INCLUDE_DIRS})
endif()

target_link_libraries(NEURAL_ARENA PRIVATE
    OpenGL::GL
    glfw
    glad::glad
    glm::glm
    imgui::imgui
    assimp::assimp
)

if(TARGET nlohmann_json::nlohmann_json)
    target_link_libraries(NEURAL_ARENA PRIVATE nlohmann_json::nlohmann_json)
endif()

if(CURL_FOUND)
    target_link_libraries(NEURAL_ARENA PRIVATE CURL::libcurl)
endif()

if(WIN32)
    target_compile_definitions(NEURAL_ARENA PRIVATE NOMINMAX)
    target_link_libraries(NEURAL_ARENA PRIVATE
        winmm
        winhttp
        ole32
    )
endif()

if(MSVC)
    target_compile_options(NEURAL_ARENA PRIVATE /utf-8 /MP)
endif()

# Always sync assets, config, and data into the executable output directory on every build
set(COPY_ASSET_COMMANDS
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:NEURAL_ARENA>/data"
)

if(EXISTS "${CMAKE_SOURCE_DIR}/assets")
    list(APPEND COPY_ASSET_COMMANDS
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:NEURAL_ARENA>/assets"
    )
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/config")
    list(APPEND COPY_ASSET_COMMANDS
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/config" "$<TARGET_FILE_DIR:NEURAL_ARENA>/config"
    )
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/data")
    list(APPEND COPY_ASSET_COMMANDS
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:NEURAL_ARENA>/data"
    )
endif()

add_custom_target(copy_assets ALL ${COPY_ASSET_COMMANDS})
add_dependencies(NEURAL_ARENA copy_assets)