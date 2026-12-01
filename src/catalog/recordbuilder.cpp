// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/recordbuilder.h"

#include <algorithm>
#include <utility>

#include "base/strings.h"

using namespace titanium::base;

namespace store {
namespace {

// The name part of a ref: app/org.example.App/x86_64/stable.
std::string refName(const std::string& ref)
{
    const size_t first = ref.find('/');
    if (first == std::string::npos)
        return {};
    const size_t second = ref.find('/', first + 1);
    if (second == std::string::npos)
        return ref.substr(first + 1);
    return ref.substr(first + 1, second - first - 1);
}

bool byName(const std::shared_ptr<const AppRecord>& a, const std::shared_ptr<const AppRecord>& b)
{
    return strings::compare(a->name, b->name) < 0;
}

// Fills a record from its AppStream component: what the application is,
// joined with the package state of the packages the component names.
void fromComponent(AppRecord& record, const AppStreamComponent& component, const CatalogInputs& inputs)
{
    record.id = component.id;
    record.name = component.name;
    record.summary = component.summary;
    record.description = component.description;
    record.developer = component.developer;
    record.license = component.license;
    record.homepage = component.homepage;
    record.icon = component.icon;
    record.screenshots = component.screenshots;
    record.categories = component.categories;
    record.keywords = component.keywords;
    // The .desktop id of a desktop application is its component id.
    record.desktopId = component.id;

    for (const std::string& packageName : component.pkgnames) {
        const auto installed = inputs.installedPackages.find(packageName);
        const bool isInstalled = installed != inputs.installedPackages.end();
        if (isInstalled) {
            record.nativeInstalled = true;
            if (inputs.updatablePackages.count(packageName))
                record.nativeUpdate = true;
            if (record.installedVersion.empty())
                record.installedVersion = installed->second;
        }
        AppRecord::Native native;
        native.packageName = packageName;
        const auto updatable = inputs.updatablePackages.find(packageName);
        if (updatable != inputs.updatablePackages.end())
            native.version = updatable->second;
        else if (isInstalled)
            native.version = installed->second;
        record.native = std::move(native);
    }

    for (const std::string& flatpakRef : component.flatpakRefs) {
        AppRecord::Flatpak flatpak;
        flatpak.ref = flatpakRef;
        const size_t last = flatpakRef.rfind('/');
        flatpak.branch = last == std::string::npos ? std::string() : flatpakRef.substr(last + 1);
        record.flatpaks.push_back(std::move(flatpak));
    }
}

} // namespace

CatalogSet buildCatalogRecords(const CatalogInputs& inputs)
{
    CatalogSet set;

    // The records are built mutable and shared-owning, so the joins below
    // can still fill them; they are handed out as const once the set is
    // complete. A record object never moves once made: whatever holds it
    // keeps a valid record however the set itself grows or is rebuilt.
    std::vector<std::shared_ptr<AppRecord>> records;

    // One record per AppStream component; the packages and the Flatpak
    // availability join it where the identities say they belong.
    records.reserve(inputs.components.size());
    for (const AppStreamComponent& component : inputs.components) {
        auto record = std::make_shared<AppRecord>();
        fromComponent(*record, component, inputs);
        records.push_back(std::move(record));
    }

    // The installed Flatpaks join the records by ref, and say what is
    // installed where the catalog had no idea.
    for (const FlatpakRefData& installed : inputs.flatpakInstalled) {
        const std::string name = refName(installed.ref);
        std::shared_ptr<AppRecord> record;
        for (const std::shared_ptr<AppRecord>& candidate : records) {
            bool match = candidate->id == name;
            if (!match) {
                for (const AppRecord::Flatpak& flatpak : candidate->flatpaks) {
                    if (flatpak.ref == installed.ref) {
                        match = true;
                        break;
                    }
                }
            }
            if (match) {
                record = candidate;
                break;
            }
        }
        if (record) {
            record->installedFlatpakRef = installed.ref;
            record->installedFlatpakSystem = installed.system;
            record->installedFlatpakBranch = installed.branch;
        } else {
            auto fresh = std::make_shared<AppRecord>();
            fresh->id = name;
            fresh->name = installed.name;
            fresh->desktopId = name;
            fresh->installedFlatpakRef = installed.ref;
            fresh->installedFlatpakSystem = installed.system;
            fresh->installedFlatpakBranch = installed.branch;
            records.push_back(std::move(fresh));
        }
    }

    // The Flatpak updates, once their check answered, mark their records.
    for (const FlatpakRefData& update : inputs.flatpakUpdates) {
        const std::string name = refName(update.ref);
        for (const std::shared_ptr<AppRecord>& candidate : records) {
            if (candidate->id != name && candidate->installedFlatpakRef != update.ref)
                continue;
            candidate->flatpakUpdate = true;
            break;
        }
    }

    // What the sources describe: every record made so far -- one per
    // AppStream component, plus the installed Flatpaks no component
    // carried. The desktop's own entries, folded in below, are not a
    // catalog: they are what is installed and nothing more.
    const std::size_t sourced = records.size();

    // The installed applications no source describes: the desktop's own
    // entries, one record each, so they are listed, found and opened like
    // every other. A desktop entry whose id a record already carries joins
    // nothing -- the record says what the application is.
    for (const DesktopEntryRecord& application : inputs.desktopEntries) {
        bool carried = false;
        for (const std::shared_ptr<AppRecord>& candidate : records) {
            if (candidate->id == application.id) {
                carried = true;
                break;
            }
        }
        if (carried)
            continue;
        auto record = std::make_shared<AppRecord>();
        record->id = application.id;
        record->desktopId = application.id;
        record->name = application.name;
        record->icon = application.icon;
        record->nativeInstalled = true; // A desktop entry of the system's own.
        records.push_back(std::move(record));
    }

    // Sorted by name, and one lookup for every record of the set.
    std::sort(records.begin(), records.end(), byName);
    set.records.reserve(records.size());
    for (std::shared_ptr<AppRecord>& record : records) {
        set.byId[record->id] = record;
        set.records.push_back(std::move(record));
    }
    set.sourced = sourced;

    return set;
}

} // namespace store
