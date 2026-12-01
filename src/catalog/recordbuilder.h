// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "backends/flatpakworker.h"
#include "catalog/apprecord.h"
#include "catalog/appstreamsource.h"

namespace store {

// A desktop entry the launcher knows, as the record builder needs it: the
// installed applications no source describes.
struct DesktopEntryRecord
{
    std::string id;
    std::string name;
    std::string icon;
};

// Everything the record set is built from, as plain data: the answers the
// catalog's sources gave on the UI loop. The builder is a pure function of
// these, so the ownership rules it establishes are testable alone.
struct CatalogInputs
{
    // One per AppStream component.
    std::vector<AppStreamComponent> components;
    // Package name to installed version.
    std::map<std::string, std::string> installedPackages;
    // Package name to the newer candidate it carries.
    std::map<std::string, std::string> updatablePackages;
    // The installed Flatpaks of both installations.
    std::vector<FlatpakRefData> flatpakInstalled;
    // The installed Flatpaks whose remote carries a newer commit.
    std::vector<FlatpakRefData> flatpakUpdates;
    // The desktop entries the desktop itself knows.
    std::vector<DesktopEntryRecord> desktopEntries;
};

// The catalog's records, built from the sources' answers.
//
// Every record is shared-owned: the catalog keeps its own set, and what the
// UI holds stays alive however the catalog is rebuilt -- the records the
// pages and the asynchronous answers use cannot dangle under a refresh.
// `records` is sorted by name; `byId` answers the lookup of every record,
// the applications only a desktop entry describes included; `sourced`
// counts the records the sources describe, so the desktop's own entries
// alone do not make a catalog out of nothing.
struct CatalogSet
{
    std::vector<std::shared_ptr<const AppRecord>> records;
    std::map<std::string, std::shared_ptr<const AppRecord>> byId;
    std::size_t sourced = 0;
};

// Builds the record set. Records merge only where the identity says they
// are the same application: an AppStream component id, a package name the
// component names, or a Flatpak ref the metadata carries -- never a
// display name.
CatalogSet buildCatalogRecords(const CatalogInputs& inputs);

} // namespace store
