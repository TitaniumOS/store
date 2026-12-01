// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "base/signal.h"

#include "ui/label.h"
#include "ui/layout.h"
#include "ui/scroll_view.h"
#include "ui/view.h"
#include "titanium/packagekit/operation.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// The page a package file opens: a .deb, a .flatpak bundle, a .flatpakref
// or a .flatpakrepo, inspected where inspection is possible, warned about
// where the file is not what a repository signed, and installed only after
// an explicit confirmation.
class SideloadPage : public ui::View
{
public:
    explicit SideloadPage(StoreWindow& store);

    // A file the desktop handed over; empty clears the page.
    void setPath(const std::string& path);

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

private:
    void clear();
    void refresh();
    void inspectDeb(const std::string& path);
    void inspectFlatpakref(const std::string& path);
    void install();

    StoreWindow& m_store;
    ui::ScrollView* m_scroll = nullptr;
    ui::Column* m_content = nullptr;
    std::vector<ui::View*> m_dynamic;
    std::vector<titanium::base::Subscription> m_subscriptions;

    // What the page is looking at.
    std::string m_path;
    enum class Kind {
        None,
        Deb,
        FlatpakBundle,
        FlatpakRef,
        FlatpakRepo,
        Unknown,
    };
    Kind m_kind = Kind::None;
    // What the inspection answered.
    std::string m_name;
    std::string m_version;
    std::string m_summary;
    std::string m_detail;
    // The .deb simulation: what installing would add, change and remove.
    std::shared_ptr<std::vector<std::string>> m_wouldInstall;
    std::shared_ptr<std::vector<std::string>> m_wouldRemove;
    bool m_inspected = false;
    bool m_blocked = false;
    std::string m_error;
    std::string m_warning;
};

} // namespace store
