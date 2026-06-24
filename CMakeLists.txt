cmake_minimum_required(VERSION 3.20)
project(EZDox VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(EZDOX_BUILD_TESTS "Build EZDox tests" ON)
option(EZDOX_USE_INJA "Use inja template engine for HTML/LaTeX targets" ON)

add_library(Klyspec INTERFACE)
target_include_directories(Klyspec INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/Klyspec
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/Klyspec/IPCtk)

add_library(MetaTk_DSLtk INTERFACE)
target_include_directories(MetaTk_DSLtk INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/MetaTk/DSLtk)

add_library(SerdeTk INTERFACE)
target_include_directories(SerdeTk INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/SerdeTk/include
  ${CMAKE_CURRENT_SOURCE_DIR}/third_party/MetaTk/DSLtk)

if(EZDOX_USE_INJA)
  add_library(Inja INTERFACE)
  target_include_directories(Inja INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/inja/include
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/inja/third_party/include)
endif()

add_library(ezdox
  src/EzDox.cpp
  stdmarkup/EZDox-Markdown.cpp
  stdmarkup/EZDox-ReStructuredText.cpp
  stdmarkup/EZDox-Docbook.cpp
  stdmarkup/EZDox-XWiki.cpp
  stdtarget/EZDox-HTML.cpp
  stdtarget/EZDox-LaTeX.cpp
  stdtarget/EZDox-Manpage.cpp
  stdtarget/EZDox-ROFF.cpp
  stdtarget/EZDox-XML.cpp
)
target_include_directories(ezdox PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(ezdox PUBLIC SerdeTk MetaTk_DSLtk Klyspec)
if(EZDOX_USE_INJA)
  target_link_libraries(ezdox PUBLIC Inja)
  target_compile_definitions(ezdox PUBLIC EZDOX_USE_INJA=1)
endif()
add_library(EZDox::ezdox ALIAS ezdox)

add_executable(ezdox-cli cli/ezdox-cli.cpp)
target_link_libraries(ezdox-cli PRIVATE ezdox)

install(TARGETS ezdox ezdox-cli)
install(DIRECTORY include/ DESTINATION include)
install(DIRECTORY manifests/ DESTINATION share/ezdox/manifests)
install(DIRECTORY templates/ DESTINATION share/ezdox/templates)

if(EZDOX_BUILD_TESTS)
  enable_testing()
  add_executable(ezdox-tests tests/ezdox_tests.cpp)
  target_link_libraries(ezdox-tests PRIVATE ezdox)
  add_test(NAME ezdox-tests COMMAND ezdox-tests)
  add_test(NAME cli-version COMMAND ezdox-cli version)
  add_test(NAME cli-help COMMAND ezdox-cli help)
  add_test(NAME cli-paths COMMAND ezdox-cli paths)
endif()
