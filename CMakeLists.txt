# SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.16)

project(titanium-store
    VERSION 0.1.2
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(TitaniumToolkit REQUIRED)
find_package(TitaniumClients REQUIRED COMPONENTS packagekit)
find_package(PkgConfig REQUIRED)

# The AppStream catalog and the Flatpak remotes are read through their own
# libraries, on the store's worker thread and the Flatpak thread.
pkg_check_modules(AppStream REQUIRED IMPORTED_TARGET appstream)
pkg_check_modules(Flatpak REQUIRED IMPORTED_TARGET flatpak)
pkg_check_modules(GLib REQUIRED IMPORTED_TARGET glib-2.0 gobject-2.0 gio-2.0)

# The installed data: the curated landing page and the Flathub
# configuration the sources page offers.
set(TITANIUM_STORE_DATA_DIR ${CMAKE_INSTALL_FULL_DATADIR}/titanium-store CACHE PATH "The store's installed data")

add_library(store-core STATIC
    src/backends/flatpakworker.cpp
    src/catalog/appstreamsource.cpp
    src/catalog/catalog.cpp
    src/catalog/descriptiontext.cpp
    src/catalog/packagekitstate.cpp
    src/catalog/recordbuilder.cpp
    src/operations/operationmanager.cpp
    src/widgets/appwidgets.cpp
    src/window/storewindow.cpp
    src/pages/appdetailspage.cpp
    src/pages/categorypage.cpp
    src/pages/discoverpage.cpp
    src/pages/downloadspage.cpp
    src/pages/installedpage.cpp
    src/pages/listpage.cpp
    src/pages/sideloadpage.cpp
    src/pages/sourcespage.cpp
    src/pages/updatespage.cpp
)
target_include_directories(store-core PUBLIC src)
target_compile_definitions(store-core PUBLIC
    TITANIUM_STORE_FEATURED="${TITANIUM_STORE_DATA_DIR}/featured.json"
    TITANIUM_STORE_FLATHUB_REPO="${TITANIUM_STORE_DATA_DIR}/flathub.flatpakrepo"
)
target_link_libraries(store-core PUBLIC
    Titanium::Toolkit
    Titanium::PackageKitClient
    PkgConfig::AppStream
    PkgConfig::Flatpak
    PkgConfig::GLib
)

add_executable(${PROJECT_NAME} src/main.cpp)
target_link_libraries(${PROJECT_NAME} PRIVATE store-core)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES
    data/featured.json
    data/flathub.flatpakrepo
    DESTINATION ${TITANIUM_STORE_DATA_DIR}
)
# The store's own AppStream metainfo, so the catalog it reads describes it
# too: one first-party component, found by its desktop entry.
install(FILES
    data/org.titanium.store.metainfo.xml
    DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
)

titanium_add_translations(titanium-store SOURCES src DESKTOP_FILES titanium-store.desktop)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/titanium-store.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
