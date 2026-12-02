// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "window/storewindow.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>

#include "catalog/catalog.h"
#include "ui/application.h"
#include "ui/test_driver.h"

using namespace store;
using titanium::ui::TestDriver;

namespace {

// The catalog's answers arrive posted on the loop: the AppStream pool on
// its worker thread, the Flatpak worker on its own. This waits for the
// answers of a fresh window.
bool answered(Catalog& catalog)
{
    return TestDriver::waitFor(
            [&] { return catalog.state() != Catalog::State::Loading; },
            std::chrono::milliseconds(10000));
}

} // namespace

// The startup path itself: the window with every page, the catalog with
// its sources, the Flatpak thread -- built, answered and shut down. The
// Installed page of the window enumerates the installed applications
// during construction, as it did when it crashed at launch.
TEST(StoreWindowTest, StartupAnswersAndShutsDown)
{
    StoreWindow window;
    Catalog& catalog = window.catalog();

    // The sources answered. Which state they answer depends on the machine:
    // one with AppStream metadata of its own -- the CI machine carries the
    // store's own metainfo, a desktop carries its catalog -- answers Ready,
    // one without answers Empty. The startup path must survive either.
    ASSERT_TRUE(answered(catalog));
    EXPECT_NE(catalog.state(), Catalog::State::Loading);
    const std::vector<std::shared_ptr<const AppRecord>> installed = catalog.installedApplications();
    for (const std::shared_ptr<const AppRecord>& record : installed)
        EXPECT_TRUE(record->installed());

    // The sections the sidebar offers all come up.
    for (const std::string& section :
         {"discover", "installed", "updates", "downloads", "sources", "category-game"})
        window.showSection(section);

    // The lookup of the installed records answers what was listed.
    for (const std::shared_ptr<const AppRecord>& record : installed)
        EXPECT_TRUE(catalog.byId(record->id));
}

// Closing and reopening: a window that answered is torn down -- every page,
// the catalog's sources, the Flatpak thread -- and a second one starts the
// whole path again. Repeated initialization must answer as the first did.
TEST(StoreWindowTest, ClosingAndReopeningAnswersAgain)
{
    {
        StoreWindow first;
        ASSERT_TRUE(answered(first.catalog()));
        EXPECT_NE(first.catalog().state(), Catalog::State::Loading);
    }
    StoreWindow second;
    ASSERT_TRUE(answered(second.catalog()));
    EXPECT_NE(second.catalog().state(), Catalog::State::Loading);
}

// The refresh storm: the registry's answers, the package state and the
// Flatpak answers each rebuild the record set, one after another, while
// the UI holds records from every one of them. Nothing a refresh does may
// disturb what is held.
TEST(StoreWindowTest, RefreshesDoNotDisturbHeldRecords)
{
    StoreWindow window;
    Catalog& catalog = window.catalog();
    ASSERT_TRUE(answered(catalog));

    std::vector<std::shared_ptr<const AppRecord>> held = catalog.records();
    const std::vector<std::shared_ptr<const AppRecord>> installed = catalog.installedApplications();
    held.insert(held.end(), installed.begin(), installed.end());

    for (int i = 0; i < 5; ++i)
        catalog.refreshInstalled();

    // The answers of the refreshes arrive posted, the Flatpak worker's
    // after its own thread ran; a few turns of the loop let them land.
    for (int turn = 0; turn < 3; ++turn) {
        std::atomic<bool> pumped{false};
        titanium::ui::Application::instance()->loop().post([&] { pumped = true; });
        ASSERT_TRUE(TestDriver::waitFor([&] { return pumped.load(); },
                                        std::chrono::milliseconds(1000)))
                << "the loop would not turn";
    }

    // The records held across the rebuilds are still themselves: readable,
    // and found under their id again.
    for (const std::shared_ptr<const AppRecord>& record : held) {
        ASSERT_FALSE(record->id.empty());
        const std::shared_ptr<const AppRecord> found = catalog.byId(record->id);
        ASSERT_TRUE(found);
        EXPECT_EQ(found->id, record->id);
    }

    // The rebuilt set answers consistently for every record it carries.
    for (const std::shared_ptr<const AppRecord>& record : catalog.records())
        EXPECT_EQ(catalog.byId(record->id)->id, record->id);
}
