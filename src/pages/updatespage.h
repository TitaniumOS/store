// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <vector>

#include "base/signal.h"

#include "ui/button.h"
#include "ui/layout.h"
#include "ui/label.h"
#include "ui/progress_bar.h"
#include "ui/scroll_view.h"
#include "ui/view.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// The updates of both package systems: the native candidates the package
// lists answer, and the Flatpaks whose remote carries a newer build. Each
// row updates on its own; Update all takes everything in one go.
class UpdatesPage : public ui::View
{
public:
    explicit UpdatesPage(StoreWindow& store);

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

private:
    void refresh();
    void updateAll();
    void checkAgain();

    StoreWindow& m_store;
    ui::ScrollView* m_scroll = nullptr;
    ui::Column* m_content = nullptr;
    ui::Label* m_empty = nullptr;
    ui::Row* m_header = nullptr;
    ui::Button* m_updateAll = nullptr;
    std::vector<ui::View*> m_dynamic;
    std::vector<titanium::base::Subscription> m_subscriptions;
    bool m_dirty = false;
};

} // namespace store
