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

// The landing page: the curated applications of the featured list, and the
// category entries that lead to the category pages.
class DiscoverPage : public ui::View
{
public:
    explicit DiscoverPage(StoreWindow& store);

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

private:
    void refresh();

    StoreWindow& m_store;
    ui::ScrollView* m_scroll = nullptr;
    ui::Column* m_content = nullptr;
    ui::Label* m_empty = nullptr;
    std::vector<ui::View*> m_dynamic;
    std::vector<titanium::base::Subscription> m_subscriptions;
    bool m_dirty = false;
};

} // namespace store
