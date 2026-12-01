// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "base/event_loop.h"
#include "base/signal.h"
#include "base/thread_pool.h"

namespace store {

// One application as AppStream describes it: the metadata standard every
// configured source -- Debian's and Titanium's repositories, the Flatpak
// remotes -- serves, reduced to plain data.
struct AppStreamComponent
{
    std::string id;
    std::string name;
    std::string summary;
    // AppStream's markup reduced to text, blank lines between paragraphs.
    std::string description;
    std::string developer;
    // The software's own license, where the metadata states one.
    std::string license;
    std::string homepage;
    // The best icon the metadata offers: a file path it names, or a theme
    // name. Empty when neither is there.
    std::string icon;
    std::vector<std::string> screenshots;
    std::vector<std::string> categories;
    std::vector<std::string> keywords;
    // The Debian packages that carry the application.
    std::vector<std::string> pkgnames;
    // The Flatpak refs the metadata knows, as app/id/arch/branch.
    std::vector<std::string> flatpakRefs;
};

// Every configured AppStream source's catalog, loaded once on a worker
// thread. The AppStream library reads what the system acquired -- Debian's
// dep11 data through apt, the Flatpak remotes' data through Flatpak -- so
// what is here is what the system's own sources say.
class AppStreamSource
{
public:
    explicit AppStreamSource(titanium::base::EventLoop* loop);

    // Loads on a worker thread; `ready` arrives on the loop's thread with
    // the components, or with an error and none.
    void load();

    bool isLoaded() const { return m_loaded; }
    const std::vector<AppStreamComponent>& components() const { return m_components; }
    // Why the catalog is empty, when it is: no metadata installed, or a
    // reader failure. Empty on success.
    const std::string& error() const { return m_error; }

    // On the loop's thread, once, with the components or the error.
    titanium::base::Signal<> ready;

private:
    titanium::base::EventLoop* m_loop;
    titanium::base::Job m_job;
    std::vector<AppStreamComponent> m_components;
    std::string m_error;
    bool m_loaded = false;
    bool m_started = false;
};

} // namespace store
