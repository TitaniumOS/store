// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/signal.h"

#include "backends/flatpakworker.h"
#include "catalog/apprecord.h"
#include "catalog/appstreamsource.h"
#include "catalog/packagekitstate.h"
#include "catalog/recordbuilder.h"

namespace store {

// The store's one catalog: every application the system's sources describe,
// whatever carries it. AppStream is the authority for what an application
// is -- its id, its names, its description and categories -- because the
// Debian and Titanium repositories and the Flatpak remotes all serve it;
// the installed state and the update candidates come from the package
// systems themselves, and the desktop entries say what is on the machine
// that no catalog mentions. Records merge only where the identity says
// they are the same application: an AppStream component id, a package
// name the component names, or a Flatpak ref the metadata carries. Never
// a display name.
//
// The records are shared-owned: the catalog holds the authoritative set,
// and every answer hands out shared ownership, so a record the UI shows,
// a page holds or an asynchronous answer still uses stays valid however
// the catalog is rebuilt underneath it.
class Catalog
{
public:
    Catalog(titanium::base::EventLoop* loop, titanium::base::dbus::Connection* systemBus,
            FlatpakWorker* flatpak);

    // Starts the initial load; the signals say when the answers arrive.
    void start();

    enum class State {
        // Reading the sources.
        Loading,
        // The records answer queries.
        Ready,
        // No catalog at all: no AppStream metadata on the machine. The
        // installed applications still answer.
        Empty,
    };
    State state() const { return m_state; }

    // Every record, sorted by name.
    const std::vector<std::shared_ptr<const AppRecord>>& records() const { return m_records; }
    // The record of that id, or null; the applications only a desktop
    // entry describes answer too.
    std::shared_ptr<const AppRecord> byId(const std::string& id) const;

    // The curated landing page: the entries of `featured` that exist in
    // the catalog, in its order.
    std::vector<std::shared_ptr<const AppRecord>> featured() const;
    // One AppStream main category, sorted by name.
    std::vector<std::shared_ptr<const AppRecord>> ofCategory(const std::string& category) const;
    // What is installed, catalog records and desktop entries alike.
    std::vector<std::shared_ptr<const AppRecord>> installedApplications() const;
    // The searches of the search field: every term must match somewhere,
    // and where it matches decides the order.
    std::vector<std::shared_ptr<const AppRecord>> search(const std::string& terms) const;

    // The system's native update candidates, as the updates page lists
    // them, and the installed Flatpaks with an update to their branch.
    struct Update
    {
        // A catalog record id, or a package name where no record exists.
        std::string recordId;
        std::string name;
        std::string currentVersion;
        std::string newVersion;
        std::string packageName;
        std::string flatpakRef;
        bool flatpak = false;
    };
    std::vector<Update> updates() const;

    // The software sources of both kinds, for the sources page.
    std::vector<SoftwareSource> softwareSources() const { return m_sources; }

    // Re-reads what changed: call after any operation the store ran, and
    // when the launcher's registry says the applications changed.
    void refreshInstalled();
    // Asks each Flatpak remote what is newer than what is installed, a
    // network answer that the updates page waits for.
    void checkFlatpakUpdates();
    // True once the Flatpak update check answered.
    bool flatpakUpdatesKnown() const { return m_flatpakUpdatesKnown; }

    PackageKitState& packageKit() { return m_packageKit; }
    AppStreamSource& appStream() { return m_appStream; }
    FlatpakWorker* flatpak() { return m_flatpak; }

    // The records or the sources changed, on the loop's thread.
    titanium::base::Signal<> changed;
    titanium::base::Signal<> sourcesChanged;

private:
    void rebuild();
    void loadSources();
    void loadFeatured();

    AppStreamSource m_appStream;
    PackageKitState m_packageKit;
    FlatpakWorker* m_flatpak;
    // The authoritative record set, sorted by name, and its lookup.
    std::vector<std::shared_ptr<const AppRecord>> m_records;
    std::map<std::string, std::shared_ptr<const AppRecord>> m_byId;
    // The records the sources describe, the desktop's own entries not
    // counted: a catalog exists only where a source says so.
    std::size_t m_sourcedRecords = 0;
    std::vector<SoftwareSource> m_sources;
    std::vector<std::string> m_featured;
    std::vector<FlatpakRefData> m_flatpakInstalled;
    std::vector<FlatpakRefData> m_flatpakUpdates;
    std::vector<SoftwareSource> m_flatpakSources;
    // The desktop entries that are installed, by id: name and icon for
    // the records no source describes.
    std::vector<DesktopEntryRecord> m_desktopApplications;
    std::vector<titanium::base::Subscription> m_subscriptions;
    State m_state = State::Loading;
    bool m_appStreamReady = false;
    bool m_installedReady = false;
    bool m_flatpakUpdatesKnown = false;
};

} // namespace store
