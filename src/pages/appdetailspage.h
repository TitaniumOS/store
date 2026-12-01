// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "base/signal.h"

#include "ui/image_view.h"
#include "ui/layout.h"
#include "ui/label.h"
#include "ui/scroll_view.h"
#include "ui/view.h"
#include "widgets/appwidgets.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// One application's own page: its identity and its action, what the
// sources say about it, and what is installed.
class AppDetailsPage : public ui::View
{
public:
    explicit AppDetailsPage(StoreWindow& store);

    // Shows a record; empty clears the page.
    void setRecord(const std::string& recordId);

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

private:
    void refresh();
    static std::string bytes(uint64_t value);

    StoreWindow& m_store;
    std::string m_recordId;
    ui::ScrollView* m_scroll = nullptr;
    ui::Column* m_content = nullptr;
    std::vector<ui::View*> m_dynamic;
    std::vector<titanium::base::Subscription> m_subscriptions;
    bool m_dirty = false;
};

} // namespace store
