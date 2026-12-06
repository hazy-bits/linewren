cmake_minimum_required(VERSION 3.27)
project(Linewren C)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
file(STRINGS VERSION linewren_version)
if(NOT linewren_version MATCHES "^(0|[1-9][0-9]?)\\.([0-9])\\.([0-9])(-dev\\.[0-9]+\\.[0-9]+)?$")
    message(FATAL_ERROR "Invalid VERSION: ${linewren_version}")
endif()
set(version_major_bcd "0x${CMAKE_MATCH_1}")
set(version_minor_patch_bcd "0x${CMAKE_MATCH_2}${CMAKE_MATCH_3}")
set(version_stage final)
if(CMAKE_MATCH_4)
    set(version_stage development)
endif()
configure_file(src/version.r.in version.r @ONLY)

option(LINEWREN_SMOKE_TEST "Run a self-test and exit instead of waiting for input" OFF)
if(LINEWREN_SMOKE_TEST)
    if(NOT CLASSIC_MAC_HARNESS_DIR)
        message(FATAL_ERROR "CLASSIC_MAC_HARNESS_DIR is required for smoke builds")
    endif()
    add_subdirectory("${CLASSIC_MAC_HARNESS_DIR}/guest"
                     "${CMAKE_CURRENT_BINARY_DIR}/classic-test")
endif()

set(editor_source src/editor-atsui.c src/document.c src/markdown.c src/markdown-presentation.c
                  src/text-files.c src/settings.c src/workspace.c vendor/md4c/md4c.c)

set(linewren_resources src/Linewren.r assets/icons/bundle.r assets/icons/classic.r
                       "${CMAKE_CURRENT_BINARY_DIR}/version.r")
set(app_license "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(md4c_license "${CMAKE_CURRENT_SOURCE_DIR}/vendor/md4c/LICENSE.md")
set(license_resource "${CMAKE_CURRENT_BINARY_DIR}/license.r")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${app_license}" "${md4c_license}")
file(READ "${app_license}" license_data HEX)
file(READ "${md4c_license}" md4c_license_data HEX)
file(WRITE "${license_resource}" "data 'TEXT' (129, \"MIT License\") { $\"${license_data}\" };\n")
file(APPEND "${license_resource}" "data 'TEXT' (130, \"MD4C License\") { $\"${md4c_license_data}\" };\n")
list(APPEND linewren_resources "${license_resource}")
if(CMAKE_SYSTEM_NAME STREQUAL "RetroCarbon")
    set(LINEWREN_OSX_ICONS tiger CACHE STRING "Icon artwork for the Carbon build")
    set_property(CACHE LINEWREN_OSX_ICONS PROPERTY STRINGS tiger leopard)
    if(NOT LINEWREN_OSX_ICONS MATCHES "^(tiger|leopard)$")
        message(FATAL_ERROR "LINEWREN_OSX_ICONS must be tiger or leopard")
    endif()
    set(icon_resources "${CMAKE_CURRENT_BINARY_DIR}/osx-icons.r")
    file(WRITE "${icon_resources}" "")
    set(icon_id 128)
    foreach(kind app document)
        set(icon "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/${LINEWREN_OSX_ICONS}/Linewren-${kind}.icns")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${icon}")
        file(READ "${icon}" icon_data HEX)
        file(APPEND "${icon_resources}" "data 'icns' (${icon_id}) { $\"${icon_data}\" };\n")
        math(EXPR icon_id "${icon_id} + 1")
    endforeach()
    list(APPEND linewren_resources "${icon_resources}")
else()
    enable_language(CXX)
    set(spelling_resources "${CMAKE_CURRENT_BINARY_DIR}/classic-spelling.r")
    file(WRITE "${spelling_resources}" "")
    set(spelling_id 128)
    foreach(stem vendor/myspell/en_US-pilot vendor/dictionaries/ru_RU/ru_RU)
        foreach(extension aff dic)
            set(dictionary "${CMAKE_CURRENT_SOURCE_DIR}/${stem}.${extension}")
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${dictionary}")
            file(READ "${dictionary}" dictionary_hex HEX)
            file(APPEND "${spelling_resources}" "data 'Spel' (${spelling_id}) { $\"${dictionary_hex}\" };\n")
            math(EXPR spelling_id "${spelling_id} + 1")
        endforeach()
    endforeach()
    list(APPEND linewren_resources "${spelling_resources}")
endif()
add_application(Linewren
    src/main.c
    ${editor_source}
    ${linewren_resources}
    CREATOR 'Lnwr'
)

target_compile_definitions(Linewren PRIVATE MD4C_USE_UTF16 LINEWREN_VERSION="${linewren_version}")
target_compile_features(Linewren PRIVATE c_std_11)
target_include_directories(Linewren PRIVATE vendor/md4c)

# MD4C's standard HTML renderer consumes UTF-8. Keep the editor parser in UTF-16.
add_library(linewren-html STATIC src/html-preview.c vendor/md4c/md4c.c
            vendor/md4c/md4c-html.c vendor/md4c/entity.c)
target_include_directories(linewren-html PRIVATE vendor/md4c)
target_compile_features(linewren-html PRIVATE c_std_11)
target_compile_definitions(linewren-html PRIVATE MD4C_USE_UTF8 md_parse=LinewrenParseUTF8)
target_compile_options(linewren-html PRIVATE -ffunction-sections)
target_link_libraries(Linewren PRIVATE linewren-html)
if(CMAKE_SYSTEM_NAME STREQUAL "RetroCarbon")
    target_sources(Linewren PRIVATE src/carbon-alloc.c src/spelling.c)
    target_compile_definitions(Linewren PRIVATE realloc=LinewrenCarbonRealloc)
    target_compile_definitions(linewren-html PRIVATE realloc=LinewrenCarbonRealloc)
else()
    target_sources(Linewren PRIVATE src/classic-spelling.c src/classic-spelling-engine.cpp
        vendor/myspell/affentry.cxx vendor/myspell/affixmgr.cxx vendor/myspell/csutil.cxx
        vendor/myspell/hashmgr.cxx vendor/myspell/myspell.cxx vendor/myspell/suggestmgr.cxx)
    target_include_directories(Linewren PRIVATE vendor/myspell)
    target_compile_options(Linewren PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions;-fno-rtti>")
    target_link_libraries(Linewren PRIVATE AppearanceLib NavigationLib InputSprocketLib ATSUnicodeLib
                                        UnicodeConverter TextCommon UnicodeUtilitiesLib FontManager InternetConfigLib DragLib
                                        ContextualMenu HTMLRenderingLib WindowsLib)
endif()

target_compile_options(Linewren PRIVATE -ffunction-sections)
set_target_properties(Linewren PROPERTIES LINK_FLAGS "-Wl,-gc-sections")

if(LINEWREN_SMOKE_TEST)
    target_link_libraries(Linewren PRIVATE classic-test)
    target_compile_definitions(Linewren PRIVATE LINEWREN_SMOKE_TEST)
endif()

install(FILES ${CMAKE_CURRENT_BINARY_DIR}/Linewren.bin DESTINATION .)
if(CMAKE_SYSTEM_NAME STREQUAL "RetroCarbon")
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/Linewren.dsk DESTINATION . RENAME Linewren.img)
endif()
