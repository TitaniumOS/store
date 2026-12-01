// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/recordbuilder.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "base/strings.h"

using namespace store;

namespace {

AppStreamComponent component(const std::string& id, const std::string& name,
                             const std::vector<std::string>& pkgnames = {})
{
    AppStreamComponent entry;
    entry.id = id;
    entry.name = name;
    entry.pkgnames = pkgnames;
    return entry;
}

DesktopEntryRecord desktopEntry(const std::string& id, const std::string& name)
{
    DesktopEntryRecord entry;
    entry.id = id;
    entry.name = name;
    entry.icon = "application-x-" + id;
    return entry;
}

FlatpakRefData installedFlatpak(const std::string& ref, const std::string& name)
{
    FlatpakRefData data;
    data.ref = ref;
    data.name = name;
    data.branch = "stable";
    data.system = true;
    return data;
}

// The names in strings::compare order, the ordering the catalog promises.
bool sortedByNames(const std::vector<std::shared_ptr<const AppRecord>>& records)
{
    for (size_t i = 1; i < records.size(); ++i) {
        if (titanium::base::strings::compare(records[i - 1]->name, records[i]->name) > 0)
            return false;
    }
    return true;
}

} // namespace

// The regression of the startup crash: the catalog enumerated the
// installed applications through pointers into a vector it kept appending
// to, so the sorting read freed memory. The record set is built with many
// locally discovered applications -- more than any allocation the builder
// starts with, so the set grows and reallocates as it is built -- and the
// ordering and the lookup must still answer.
TEST(RecordBuilderTest, ManyLocalApplicationsSortAndLookup)
{
    CatalogInputs inputs;
    // A few components, so the local entries grow the set between them.
    inputs.components = {
        component("org.titanium.Files", "Files", {"titanium-filemanager"}),
        component("org.titanium.Terminal", "Terminal", {"titanium-terminal"}),
        component("firefox-esr.desktop", "Firefox ESR", {"firefox-esr"}),
    };
    // Three hundred locally discovered applications: the desktop entries
    // of everything installed that no source describes.
    for (int i = 0; i < 300; ++i) {
        const std::string id = "com.example.Local" + std::to_string(i);
        inputs.desktopEntries.push_back(desktopEntry(id, "Local Application " + std::to_string(i)));
    }

    const CatalogSet set = buildCatalogRecords(inputs);

    // Every application answered, and the set is sorted by name.
    ASSERT_EQ(set.records.size(), inputs.components.size() + inputs.desktopEntries.size());
    EXPECT_TRUE(sortedByNames(set.records));

    // The lookup answers every record of the set, local ones included.
    ASSERT_EQ(set.byId.size(), set.records.size());
    for (const std::shared_ptr<const AppRecord>& record : set.records) {
        const auto found = set.byId.find(record->id);
        ASSERT_NE(found, set.byId.end()) << record->id << " is not in the lookup";
        EXPECT_EQ(found->second, record);
    }
    for (const DesktopEntryRecord& entry : inputs.desktopEntries) {
        const std::shared_ptr<const AppRecord> record = set.byId.at(entry.id);
        ASSERT_TRUE(record);
        EXPECT_EQ(record->name, entry.name);
        EXPECT_EQ(record->icon, entry.icon);
        EXPECT_EQ(record->desktopId, entry.id);
        EXPECT_TRUE(record->installed());
    }

    // The local entries alone did not make a catalog: only the components
    // the sources describe count.
    EXPECT_EQ(set.sourced, inputs.components.size());
}

// What the UI holds stays valid however the catalog is rebuilt: the
// records are shared-owned, so a refresh that replaces the whole set
// cannot free a record a page still shows or an answer still fills in.
TEST(RecordBuilderTest, HeldRecordsSurviveRebuilds)
{
    CatalogInputs first;
    first.components = {component("org.titanium.Files", "Files", {"titanium-filemanager"})};
    for (int i = 0; i < 200; ++i)
        first.desktopEntries.push_back(
                desktopEntry("com.example.Held" + std::to_string(i), "Held " + std::to_string(i)));

    const CatalogSet set = buildCatalogRecords(first);
    std::vector<std::shared_ptr<const AppRecord>> held = set.records;
    const std::shared_ptr<const AppRecord> heldFirst = set.byId.at("org.titanium.Files");

    // A rebuild with different answers: most of what was held is gone from
    // the new set, one record changed underneath, and the set grew again
    // with a wave of new local entries.
    CatalogInputs second;
    second.components = {component("org.titanium.Files", "Files (renamed)", {"titanium-filemanager"})};
    for (int i = 0; i < 250; ++i)
        second.desktopEntries.push_back(
                desktopEntry("com.example.Fresh" + std::to_string(i), "Fresh " + std::to_string(i)));
    const CatalogSet rebuilt = buildCatalogRecords(second);

    EXPECT_NE(rebuilt.records.size(), held.size());
    EXPECT_NE(rebuilt.byId.at("org.titanium.Files")->name, heldFirst->name);

    // The held records are as they were read, and still readable.
    for (const std::shared_ptr<const AppRecord>& record : held)
        EXPECT_FALSE(record->name.empty());
    EXPECT_EQ(heldFirst->name, "Files");
    EXPECT_EQ(held.at(0)->name, "Files");
}

// Repeated refreshes of unchanged answers answer the same set.
TEST(RecordBuilderTest, RepeatedBuildsAgree)
{
    CatalogInputs inputs;
    inputs.components = {component("org.titanium.Terminal", "Terminal", {"titanium-terminal"}),
                         component("org.titanium.Settings", "Settings", {"titanium-settings"})};
    inputs.installedPackages = {{"titanium-terminal", "1.0-1"}};
    inputs.desktopEntries = {desktopEntry("com.example.Installed", "An installed one")};

    const CatalogSet first = buildCatalogRecords(inputs);
    const CatalogSet second = buildCatalogRecords(inputs);

    ASSERT_EQ(first.records.size(), second.records.size());
    for (size_t i = 0; i < first.records.size(); ++i) {
        EXPECT_EQ(first.records[i]->id, second.records[i]->id);
        EXPECT_EQ(first.records[i]->name, second.records[i]->name);
        EXPECT_EQ(first.records[i]->installed(), second.records[i]->installed());
    }
}

// The joins: a package state marks its component installed and current,
// an installed Flatpak joins the record of its id -- or makes one -- and a
// desktop entry a component already carries adds nothing.
TEST(RecordBuilderTest, SourcesJoinByIdentity)
{
    CatalogInputs inputs;
    inputs.components = {
        component("org.titanium.Files", "Files", {"titanium-filemanager"}),
        component("org.example.FlatCarried", "Flat Carried", {"flat-carried"}),
    };
    inputs.components[1].flatpakRefs = {"app/org.example.FlatCarried/x86_64/stable"};
    inputs.installedPackages = {{"titanium-filemanager", "1.0-1"}};
    inputs.updatablePackages = {{"titanium-filemanager", "1.1-1"}};
    inputs.flatpakInstalled = {
        installedFlatpak("app/org.example.FlatCarried/x86_64/stable", "Flat Carried"),
        installedFlatpak("app/org.example.OnlyFlatpak/x86_64/stable", "Only Flatpak"),
    };
    // A desktop entry whose id a component carries, and one that is only
    // the desktop's own.
    inputs.desktopEntries = {desktopEntry("org.titanium.Files", "Files"),
                             desktopEntry("com.example.DeskOnly", "Desk Only")};

    const CatalogSet set = buildCatalogRecords(inputs);

    ASSERT_EQ(set.records.size(), 4u); // 2 components + 1 flatpak-only + 1 local

    const std::shared_ptr<const AppRecord> files = set.byId.at("org.titanium.Files");
    EXPECT_TRUE(files->nativeInstalled);
    EXPECT_TRUE(files->nativeUpdate);
    EXPECT_EQ(files->installedVersion, "1.0-1");
    ASSERT_TRUE(files->native.has_value());
    EXPECT_EQ(files->native->version, "1.1-1"); // The newer candidate.

    const std::shared_ptr<const AppRecord> carried = set.byId.at("org.example.FlatCarried");
    EXPECT_EQ(carried->installedFlatpakRef, "app/org.example.FlatCarried/x86_64/stable");
    EXPECT_TRUE(carried->installed());
    EXPECT_TRUE(carried->multiSource());

    const std::shared_ptr<const AppRecord> onlyFlatpak = set.byId.at("org.example.OnlyFlatpak");
    EXPECT_TRUE(onlyFlatpak->installed());
    EXPECT_EQ(onlyFlatpak->name, "Only Flatpak");

    const std::shared_ptr<const AppRecord> local = set.byId.at("com.example.DeskOnly");
    EXPECT_TRUE(local->installed());
    EXPECT_EQ(local->desktopId, "com.example.DeskOnly");

    EXPECT_EQ(set.sourced, 3u); // The components and the flatpak-only record.
}

// A Flatpak update marks the record of the ref it updates, whichever way
// the record was made.
TEST(RecordBuilderTest, FlatpakUpdatesMarkTheirRecords)
{
    CatalogInputs inputs;
    inputs.components = {component("org.example.Updatable", "Updatable")};
    inputs.flatpakInstalled = {installedFlatpak("app/org.example.Updatable/x86_64/stable", "Updatable")};
    inputs.flatpakUpdates = {installedFlatpak("app/org.example.Updatable/x86_64/stable", "Updatable")};

    const CatalogSet set = buildCatalogRecords(inputs);
    const std::shared_ptr<const AppRecord> record = set.byId.at("org.example.Updatable");
    EXPECT_TRUE(record->flatpakUpdate);
    EXPECT_TRUE(record->updateAvailable());
}

// An empty machine: no sources, nothing installed. The set is empty and
// the lookup answers nothing.
TEST(RecordBuilderTest, EmptyInputsAnswerAnEmptySet)
{
    const CatalogSet set = buildCatalogRecords(CatalogInputs{});
    EXPECT_TRUE(set.records.empty());
    EXPECT_TRUE(set.byId.empty());
    EXPECT_EQ(set.sourced, 0u);
}
