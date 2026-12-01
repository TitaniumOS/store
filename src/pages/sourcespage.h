// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <vector>

#include "base/signal.h"

#include "ui/label.h"
#include "ui/layout.h"
#include "ui/scroll_view.h"
#include "ui/view.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// The software sources of both package systems: the native repositories,
// each with its own enablement, and the Flatpak remotes beside them; and
// Flathub's own configuration when the system does not have it.
class SourcesPage : public ui::View
{
public:
    explicit SourcesPage(StoreWindow& store);

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

private:
    void refresh();
    void addFlathub();

    StoreWindow& m_store;
    ui::ScrollView* m_scroll = nullptr;
    ui::Column* m_content = nullptr;
    std::vector<ui::View*> m_dynamic;
    ui::View* m_flathubCard = nullptr;
    ui::Label* m_flathubStatus = nullptr;
    std::vector<titanium::base::Subscription> m_subscriptions;
    bool m_flathubPresent = true;
    bool m_flathubBusy = false;
    std::string m_flathubError;
    bool m_dirty = false;
};

} // namespace store
