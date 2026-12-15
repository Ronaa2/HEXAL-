cmake_minimum_required(VERSION 3.16)

# Source unique de vérité pour la version HEXAL (fichier racine VERSION)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _HEXAL_VER_RAW)
string(STRIP "${_HEXAL_VER_RAW}" HEXAL_VERSION)
string(REGEX MATCHALL "[0-9]+" _HEXAL_VER_PARTS "${HEXAL_VERSION}")
list(GET _HEXAL_VER_PARTS 0 HEXAL_VERSION_MAJOR)
list(GET _HEXAL_VER_PARTS 1 HEXAL_VERSION_MINOR)
list(GET _HEXAL_VER_PARTS 2 HEXAL_VERSION_PATCH)

project(HEXAL VERSION ${HEXAL_VERSION} LANGUAGES CXX)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/src/common/hx_version.hpp.in"
  "${CMAKE_CURRENT_BINARY_DIR}/generated/hx_version_gen.hpp"
  @ONLY
)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_cli.rc.in")
  configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_cli.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/hexal_cli.rc"
    @ONLY
  )
endif()
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_setup.rc.in")
  configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_setup.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/hexal_setup.rc"
    @ONLY
  )
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Cross-platform RPATH so hexal, libhexal_qt6 and libhexal_3d locate each other cleanly on Linux & macOS ARM64
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
if(APPLE)
  set(CMAKE_MACOSX_RPATH ON)
  set(CMAKE_BUILD_RPATH "@executable_path;@loader_path")
  set(CMAKE_INSTALL_RPATH "@executable_path;@executable_path/../lib;@executable_path/../Frameworks;@loader_path")
elseif(UNIX)
  set(CMAKE_BUILD_RPATH "$ORIGIN")
  set(CMAKE_INSTALL_RPATH "$ORIGIN:$ORIGIN/../lib:$ORIGIN/../lib/hexal")
endif()

# Auto-discover Qt 6 SDK on Windows if CMAKE_PREFIX_PATH is not explicitly provided
if(WIN32 AND NOT CMAKE_PREFIX_PATH)
  foreach(_qt_hint "C:/Qt/6.8.3/msvc2022_64" "C:/Qt/6.8.2/msvc2022_64" "C:/Qt/6.8.0/msvc2022_64" "C:/Qt/6.7.3/msvc2022_64")
    if(EXISTS "${_qt_hint}/lib/cmake/Qt6")
      list(APPEND CMAKE_PREFIX_PATH "${_qt_hint}")
      break()
    endif()
  endforeach()
endif()

# 1. Helper tool to embed compiled runtime PE image as a C++ byte array (no Python required)
add_executable(hexal_bin2cpp tools/bin2cpp.cpp)

# 2. HEXAL Native Runtime & Standard Library (ZERO lexer/parser/AST/interpreter!)
add_library(hexal_rt_lib STATIC
  src/runtime/hx_core.cpp
  src/runtime/hx_stdlib_core.cpp
  src/runtime/hx_stdlib_net.cpp
  src/runtime/hx_stdlib_web_ai.cpp
  src/runtime/hx_stdlib_31.cpp
  src/runtime/hx_extensions.cpp
)
target_include_directories(hexal_rt_lib PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
if(MSVC)
  target_compile_options(hexal_rt_lib PRIVATE /W3 /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS /guard:cf-)
else()
  target_compile_options(hexal_rt_lib PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
if(WIN32)
  target_link_libraries(hexal_rt_lib PUBLIC ws2_32 winhttp bcrypt winmm)
else()
  find_package(Threads REQUIRED)
  target_link_libraries(hexal_rt_lib PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()

# 3. Standalone Runtime PE Base (embedded inside hexal.exe for zero-dependency native PE linking)
add_executable(hexal_rt_base src/runtime/hx_rt_main.cpp)
target_link_libraries(hexal_rt_base PRIVATE hexal_rt_lib)
if(MSVC)
  target_compile_options(hexal_rt_base PRIVATE /W3 /utf-8 /guard:cf-)
  target_link_options(hexal_rt_base PRIVATE /GUARD:NO /DEBUG:NONE)
endif()

# Embed hexal_rt_base executable into C++ source
set(EMBEDDED_RT_CPP "${CMAKE_CURRENT_BINARY_DIR}/generated/hx_rt_base_embedded.cpp")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
  OUTPUT "${EMBEDDED_RT_CPP}"
  COMMAND hexal_bin2cpp "$<TARGET_FILE:hexal_rt_base>" "${EMBEDDED_RT_CPP}" HX_RT_BASE_PE
  DEPENDS hexal_bin2cpp hexal_rt_base
  COMMENT "Embedding HEXAL ${HEXAL_VERSION} native runtime base image into compiler"
)

# 4. HEXAL Compiler Core Library (shared between hexal CLI and unit tests)
set(HEXAL_COMPILER_SOURCES
  src/common/diagnostic.cpp
  src/lexer/lexer.cpp
  src/parser/parser.cpp
  src/parser/macro_expander.cpp
  src/parser/formatter.cpp
  src/sema/modules.cpp
  src/sema/sema.cpp
  src/ir/ir_builder.cpp
  src/ir/ir_opt.cpp
  src/ir/ir_vm.cpp
  src/backend/x86_64_asm.cpp
  src/backend/x86_64_codegen.cpp
  src/backend/pe_linker.cpp
  src/backend/elf_emitter.cpp
  src/backend/macho_emitter.cpp
  src/lsp/lsp_server.cpp
  src/ai/security_analyzer.cpp
  src/ai/ai_export.cpp
  src/ai/ecosystem_tools.cpp
  src/ai/mcp_server.cpp
  "${EMBEDDED_RT_CPP}"
)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/debug/dap_server.cpp")
  list(APPEND HEXAL_COMPILER_SOURCES src/debug/dap_server.cpp)
endif()

add_library(hexal_compiler_lib STATIC ${HEXAL_COMPILER_SOURCES})
target_include_directories(hexal_compiler_lib PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(hexal_compiler_lib PUBLIC hexal_rt_lib)
if(MSVC)
  target_compile_options(hexal_compiler_lib PRIVATE /W3 /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(hexal_compiler_lib PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# 5. Main HEXAL CLI Executable (with Win32 icon, French VERSIONINFO & asInvoker manifest)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_BINARY_DIR}/generated/hexal_cli.rc")
  add_executable(hexal src/cli/main.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/hexal_cli.rc")
  target_include_directories(hexal PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/installer")
elseif(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_cli.rc")
  add_executable(hexal src/cli/main.cpp installer/hexal_cli.rc)
else()
  add_executable(hexal src/cli/main.cpp)
endif()
target_link_libraries(hexal PRIVATE hexal_compiler_lib)
if(MSVC)
  target_compile_options(hexal PRIVATE /W3 /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS)
  target_link_options(hexal PRIVATE /MANIFEST:NO)
endif()

# 6. Pluggable Qt 6 Graphics, Media & SQLite Runtime Plugin (`hexal_qt6.dll` / `libhexal_qt6.so` / `.dylib`)
find_package(Qt6 QUIET COMPONENTS Core Gui Widgets Quick Qml QuickWidgets QuickControls2 Multimedia Sql OpenGL OpenGLWidgets OPTIONAL_COMPONENTS Svg)
if(Qt6_FOUND)
  message(STATUS "HEXAL ${HEXAL_VERSION}: Qt ${Qt6_VERSION} détecté — compilation de hexal_qt6 et du moteur 3D optionnel hexal_3d")
  add_library(hexal_qt6 SHARED
    src/qt/qt_common.hpp
    src/qt/qt_widgets_anim.cpp
    src/qt/qt_media_db.cpp
  )
  set_target_properties(hexal_qt6 PROPERTIES
    AUTOMOC ON
    PREFIX ""
  )
  if(MSVC)
    # Qt 6 official Windows binaries link against MultiThreadedDLL (/MD); pure C ABI boundary keeps CRT isolated!
    set_target_properties(hexal_qt6 PROPERTIES
      MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
    )
    target_compile_options(hexal_qt6 PRIVATE /W3 /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS)
  else()
    set_target_properties(hexal_qt6 PROPERTIES PREFIX "lib")
    target_compile_options(hexal_qt6 PRIVATE -Wall -Wextra -Wno-unused-parameter)
  endif()
  target_include_directories(hexal_qt6 PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_link_libraries(hexal_qt6 PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets
    Qt6::Quick Qt6::Qml Qt6::QuickWidgets Qt6::QuickControls2
    Qt6::Multimedia Qt6::Sql
  )
  if(TARGET Qt6::Svg)
    target_link_libraries(hexal_qt6 PRIVATE Qt6::Svg)
  endif()

  # 6b. Modular Optional 3D Engine (`hexal_3d.dll` / `libhexal_3d.so` / `.dylib`) — zero overhead for non-3D apps!
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/qt3d/hexal_3d.cpp")
    add_library(hexal_3d SHARED src/qt3d/hexal_3d.cpp)
    set_target_properties(hexal_3d PROPERTIES AUTOMOC ON PREFIX "")
    if(MSVC)
      set_target_properties(hexal_3d PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
      target_compile_options(hexal_3d PRIVATE /W3 /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS)
    else()
      set_target_properties(hexal_3d PROPERTIES PREFIX "lib")
      target_compile_options(hexal_3d PRIVATE -Wall -Wextra -Wno-unused-parameter)
      if(APPLE)
        target_compile_definitions(hexal_3d PRIVATE GL_SILENCE_DEPRECATION)
      endif()
    endif()
    target_include_directories(hexal_3d PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(hexal_3d PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)
  endif()
else()
  message(WARNING "HEXAL ${HEXAL_VERSION}: Qt 6 introuvable (CMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}) — hexal_qt6 et hexal_3d non compilés")
endif()

# 7. Native Modern 8-Step Windows Installer (`HEXAL-${HEXAL_VERSION}-Setup.exe`, asInvoker non-admin!)
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_setup.cpp")
  if(EXISTS "${CMAKE_CURRENT_BINARY_DIR}/generated/hexal_setup.rc")
    add_executable(hexal_setup WIN32 installer/hexal_setup.cpp "${CMAKE_CURRENT_BINARY_DIR}/generated/hexal_setup.rc")
  elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/installer/hexal_setup.rc")
    add_executable(hexal_setup WIN32 installer/hexal_setup.cpp installer/hexal_setup.rc)
  else()
    add_executable(hexal_setup WIN32 installer/hexal_setup.cpp)
  endif()
  target_include_directories(hexal_setup PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}/generated" "${CMAKE_CURRENT_SOURCE_DIR}/installer")
  set_target_properties(hexal_setup PROPERTIES OUTPUT_NAME "HEXAL-${HEXAL_VERSION}-Setup")
  target_link_libraries(hexal_setup PRIVATE comctl32 shell32 advapi32 ole32 user32 gdi32 shlwapi)
  if(MSVC)
    target_compile_options(hexal_setup PRIVATE /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS)
    target_link_options(hexal_setup PRIVATE /MANIFEST:NO)
  endif()
endif()

# 8. C++ Unit Tests (enabled if tests/unit_tests.cpp exists)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/unit_tests.cpp")
  add_executable(hexal_unit_tests tests/unit_tests.cpp)
  target_link_libraries(hexal_unit_tests PRIVATE hexal_compiler_lib)
  if(MSVC)
    target_compile_options(hexal_unit_tests PRIVATE /W3 /utf-8 /permissive- /D_CRT_SECURE_NO_WARNINGS)
  endif()
endif()

install(TARGETS hexal RUNTIME DESTINATION bin)
if(TARGET hexal_qt6)
  install(TARGETS hexal_qt6 RUNTIME DESTINATION bin LIBRARY DESTINATION lib)
endif()
if(TARGET hexal_3d)
  install(TARGETS hexal_3d RUNTIME DESTINATION bin LIBRARY DESTINATION lib)
endif()

# 9. Cross-platform CTest integration (`ctest --test-dir build --output-on-failure`)
enable_testing()
if(TARGET hexal_unit_tests)
  add_test(NAME hexal_unit_tests COMMAND $<TARGET_FILE:hexal_unit_tests>)
endif()
add_test(NAME hexal_version_detail COMMAND $<TARGET_FILE:hexal> version --detail)
add_test(NAME hexal_diagnostic COMMAND $<TARGET_FILE:hexal> diagnostic)
add_test(NAME hexal_environnement COMMAND $<TARGET_FILE:hexal> environnement --format json)
add_test(NAME hexal_modules_verifier
  COMMAND $<TARGET_FILE:hexal> modules verifier --dossier "${CMAKE_CURRENT_SOURCE_DIR}/tests/modules"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)
set_tests_properties(hexal_modules_verifier PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME hexal_integration_suite
  COMMAND $<TARGET_FILE:hexal> tester "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration"
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)
set_tests_properties(hexal_integration_suite PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(TARGET hexal_3d)
  add_test(NAME hexal_3d_tutorial29
    COMMAND $<TARGET_FILE:hexal> "${CMAKE_CURRENT_SOURCE_DIR}/exemples/tutoriels/29_scene_3d_interactive.hex" --auto-test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )
  set_tests_properties(hexal_3d_tutorial29 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  add_test(NAME hexal_3d_studio
    COMMAND $<TARGET_FILE:hexal> "${CMAKE_CURRENT_SOURCE_DIR}/applications/hexal_3d_studio/src/principal.hex" --auto-test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/applications/hexal_3d_studio"
  )
  set_tests_properties(hexal_3d_studio PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

  add_test(NAME hexal_explorer_3d
    COMMAND $<TARGET_FILE:hexal> "${CMAKE_CURRENT_SOURCE_DIR}/applications/hexal_file_explorer/src/principal.hex" --auto-test
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/applications/hexal_file_explorer"
  )
  set_tests_properties(hexal_explorer_3d PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
find_program(NODE_EXE node)
if(NODE_EXE)
  add_test(NAME hexal_mcp_server
    COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mcp.js" $<TARGET_FILE:hexal>
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  )
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_http_server.js")
    add_test(NAME hexal_http_server_external
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_http_server.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_50_diagnostics.js")
    add_test(NAME hexal_50_diagnostics
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_50_diagnostics.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ecosystem_31.js")
    add_test(NAME hexal_ecosystem_31
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ecosystem_31.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/valider_ai_context.js")
    add_test(NAME hexal_ai_context_validator
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/valider_ai_context.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_memoire_arc.js")
    add_test(NAME hexal_memoire_arc
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_memoire_arc.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    set_tests_properties(hexal_memoire_arc PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sema_negatif_302.js")
    add_test(NAME hexal_sema_302
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_sema_negatif_302.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_francisation_ci.js")
    add_test(NAME hexal_francisation_ci
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_francisation_ci.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
  endif()
  if(TARGET hexal_3d AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_3d_rendu.js")
    add_test(NAME hexal_3d_rendu_reel
      COMMAND "${NODE_EXE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_3d_rendu.js" $<TARGET_FILE:hexal>
      WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    set_tests_properties(hexal_3d_rendu_reel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
endif()
