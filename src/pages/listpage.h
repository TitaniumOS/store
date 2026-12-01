// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <vector>

#include "base/signal.h"

#include "ui/label.h"
#include "ui/layout.h"
#include "ui/scroll_view.h"
#include "ui/view.h"
#include "widgets/appwidgets.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// A page that lists applications: a scrolling column of rows, filled from
// the catalog and refilled when the catalog changes. The rows are reused;
// the empty state is a message of the page's own.
class ListPage : public ui::View
{
public:
    ListPage(StoreWindow& store, std::string emptyMessage);

    // Replaces the list with these record ids.
    void setRecords(const std::vector<std::string>& recordIds);

protected:
    void layout() override;
    void paint(ui::Painter& painter) override;

    StoreWindow& m_store;
    ui::Column* content() const { return m_content; }
    ui::ScrollView* scroll() const { return m_scroll; }
    // Between the rows; a page adds its own headings and buttons first.
    void addRow(const std::string& recordId);
    // The catalog changed under the page; the default refills the rows on
    // the next layout, a page of its own queries overrides it.
    virtual void catalogChanged();

private:
    void rebuild();

    std::string m_emptyMessage;
    ui::ScrollView* m_scroll = nullptr;
    ui::Column* m_content = nullptr;
    ui::Label* m_empty = nullptr;
    std::vector<std::string> m_recordIds;
    std::vector<AppListRow*> m_rows;
    std::vector<titanium::base::Subscription> m_subscriptions;
    bool m_dirty = false;
};

} // namespace store
