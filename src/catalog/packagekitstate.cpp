// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "catalog/packagekitstate.h"

using namespace titanium::base;

namespace store {

PackageKitState::PackageKitState(titanium::base::dbus::Connection* bus)
    : m_catalog(bus)
    , m_updates(bus)
{
    m_subscriptions.push_back(m_updates.changed.connect([this] {
        m_updatable.clear();
        for (const titanium::packagekit::Package& package : m_updates.packages())
            m_updatable[package.name()] = package.version();
        changed.emit();
    }));
    m_subscriptions.push_back(m_updates.installed.connect([this] {
        // The system changed underneath: what is installed now is not what
        // was listed before.
        if (m_installedAsked)
            listInstalled();
    }));
}

void PackageKitState::load()
{
    m_updates.load();
    listInstalled();
}

void PackageKitState::check(bool interactive)
{
    m_updates.check(interactive);
    // The check refetches the lists; the installed set follows with them.
    listInstalled();
}

void PackageKitState::listInstalled()
{
    m_installedAsked = true;
    m_catalog.packages(titanium::packagekit::filter::installed | titanium::packagekit::filter::arch,
                       [this](const std::vector<titanium::packagekit::Package>& packages,
                              const titanium::packagekit::Transaction::Result&) {
                           std::map<std::string, std::string> installed;
                           for (const titanium::packagekit::Package& package : packages)
                               installed[package.name()] = package.version();
                           if (installed == m_installed)
                               return;
                           m_installed = std::move(installed);
                           changed.emit();
                       });
}

} // namespace store
