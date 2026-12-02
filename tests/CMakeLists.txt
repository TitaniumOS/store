# SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
# SPDX-License-Identifier: BSD-3-Clause

find_package(GTest REQUIRED)
include(GoogleTest)

# The catalog's record builder: the ownership, the sorting and the lookup
# of the record set, without the sources that feed it. The toolkit answers
# the name ordering; nothing else of the desktop is needed here.
add_executable(store-record-tests
    recordbuilder/main.cpp
    recordbuilder/recordbuilder_test.cpp
    ../src/catalog/recordbuilder.cpp
)
target_link_libraries(store-record-tests PRIVATE Titanium::Toolkit GTest::gtest)
target_include_directories(store-record-tests PRIVATE ../src)
gtest_discover_tests(store-record-tests PROPERTIES LABELS catalog)

# The window at the centre of the store, built and torn down through the
# real startup path: the catalog's sources, the Flatpak thread and every
# page, on the headless session the toolkit's test driver provides. One
# running copy at a time: the tests share the session's bus names.
add_executable(store-window-tests
    window/main.cpp
    window/storewindow_test.cpp
)
target_link_libraries(store-window-tests PRIVATE store-core GTest::gtest)
gtest_discover_tests(store-window-tests PROPERTIES LABELS scenario RESOURCE_LOCK store-window)

# The description markup conversion: 0.1.1 read a null replacement from the
# tag table as a C string inside the catalog's worker thread, and the store
# died at the first <em> or <code> a populated catalog's description
# carried. The conversion is pure text, so it is tested without the
# catalog's sources, the AppStream library or the desktop around it.
add_executable(store-description-tests
    description/main.cpp
    description/descriptiontext_test.cpp
    ../src/catalog/descriptiontext.cpp
)
target_link_libraries(store-description-tests PRIVATE GTest::gtest)
target_include_directories(store-description-tests PRIVATE ../src)
gtest_discover_tests(store-description-tests PROPERTIES LABELS catalog)
