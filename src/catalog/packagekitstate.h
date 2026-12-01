// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <map>
#include <string>
#include <vector>

#include "base/dbus.h"
#include "base/signal.h"
#include "titanium/packagekit/catalog.h"
#include "titanium/packagekit/updates.h"

namespace store {

// The native side's installed state, through the framework's PackageKit
// clients: which packages are installed and which have updates, kept as the
// session runs, following an update another client started where one is.
class PackageKitState
{
public:
    explicit PackageKitState(titanium::base::dbus::Connection* bus);

    // Lists what the package lists already know without fetching them
    // again, and follows an update PackageKit is running, as after this
    // process restarted in the middle of one.
    void load();
    // Fetches the lists, then lists the updates; interactive asks the
    // session's polkit agent where the refresh needs it.
    void check(bool interactive);

    // Package name to installed version.
    const std::map<std::string, std::string>& installed() const { return m_installed; }
    // Package names with a newer candidate.
    const std::map<std::string, std::string>& updatable() const { return m_updatable; }
    // Whether a package is installed.
    bool isInstalled(const std::string& packageName) const { return m_installed.count(packageName) != 0; }

    // The updates client, for the updates page's own state and actions.
    titanium::packagekit::Updates& updates() { return m_updates; }
    // The catalog of read-only requests.
    titanium::packagekit::Catalog& catalog() { return m_catalog; }

    // Any of the above changed, on the loop's thread.
    titanium::base::Signal<> changed;

private:
    void listInstalled();

    titanium::packagekit::Catalog m_catalog;
    titanium::packagekit::Updates m_updates;
    std::map<std::string, std::string> m_installed;
    std::map<std::string, std::string> m_updatable;
    std::vector<titanium::base::Subscription> m_subscriptions;
    bool m_installedAsked = false;
};

} // namespace store
