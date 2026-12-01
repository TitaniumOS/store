// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <vector>

#include "base/signal.h"

#include "ui/label.h"
#include "ui/layout.h"
#include "ui/progress_bar.h"
#include "ui/scroll_view.h"
#include "ui/view.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// Every operation the store was asked for, however the pages were
// navigated or the store was closed and opened again: what runs with its
// progress, what waits, and how each ended.
class DownloadsPage : public ui::View
{
public:
    explicit DownloadsPage(StoreWindow& store);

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
