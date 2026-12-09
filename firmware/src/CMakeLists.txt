# PlatformIO passes the environment name in different ways.
# We try to detect it to select the correct main file.
set(CURRENT_ENV $ENV{PIO_ENV})

if(NOT CURRENT_ENV)
    if(CMAKE_BINARY_DIR MATCHES "collar")
        set(CURRENT_ENV "collar")
    elseif(CMAKE_BINARY_DIR MATCHES "terminal")
        set(CURRENT_ENV "terminal")
    endif()
endif()

if(NOT CURRENT_ENV)
    # If not in env, it might be passed as a define or we can try to infer from project name if it contains it
    # But let's try to use the BOARD_TYPE defines which ARE passed to the compiler.
    # However, CMake logic needs it at configure time.
    message(STATUS "PIO_ENV not found in environment, checking other markers...")
endif()

message(STATUS "Building for Environment: ${CURRENT_ENV}")

# Seçilen ortama göre main.c ve özel dosyaları belirle
if(CURRENT_ENV STREQUAL "collar")
    file(GLOB_RECURSE app_sources "collar/*.c")
    set(include_dirs "collar")
elseif(CURRENT_ENV STREQUAL "terminal")
    file(GLOB_RECURSE app_sources "terminal/*.c")
    set(include_dirs "terminal")
else()
    # Fallback: If CURRENT_ENV is empty, we might be in a state where we need to guess.
    # We'll try to look at the build flags if possible, but for now let's just 
    # use a more flexible glob that might be filtered by PlatformIO's src_filter
    # or just include both and let the compiler handle it via #ifdef in a common main.
    
    # Actually, let's try to detect based on the target chip as a hint
    if(IDF_TARGET STREQUAL "esp32c6")
        set(CURRENT_ENV "terminal")
        file(GLOB_RECURSE app_sources "terminal/*.c")
        set(include_dirs "terminal")
    elseif(IDF_TARGET STREQUAL "esp32s3")
        set(CURRENT_ENV "collar")
        file(GLOB_RECURSE app_sources "collar/*.c")
        set(include_dirs "collar")
    else()
        file(GLOB_RECURSE app_sources "collar/*.c")
        set(include_dirs "collar")
    endif()
endif()

message(STATUS "Selected sources for ${CURRENT_ENV}: ${app_sources}")

# Tüm kaynak dosyalarını birleştir
list(APPEND all_sources ${app_sources} ${common_sources})

# Bileşeni kaydet
idf_component_register(SRCS ${all_sources}
                       INCLUDE_DIRS "." ${include_dirs})
