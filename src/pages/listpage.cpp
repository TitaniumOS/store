// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/listpage.h"

#include "catalog/catalog.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "window/storewindow.h"

using namespace titanium::ui;

namespace store {

ListPage::ListPage(StoreWindow& store, std::string emptyMessage)
    : m_store(store)
    , m_emptyMessage(std::move(emptyMessage))
{
    m_scroll = addChild<ScrollView>();
    m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    m_content = m_scroll->setContent<Column>();
    m_content->setMargins(Margins{0, 10, 0, 20});
    m_content->setSpacing(2);

    m_empty = addChild<Label>(m_emptyMessage);
    m_empty->setColor(ColorId::DisabledText);
    m_empty->setWrap(true);
    m_empty->setTextAlignment(Label::TextAlignment::Center);
    m_empty->setLayoutHints({.fillWidth = true, .alignment = Alignment::Center});

    // Every page follows the catalog and its operations on its own.
    m_subscriptions.push_back(m_store.catalog().changed.connect([this] { catalogChanged(); }));
    m_subscriptions.push_back(m_store.operations().changed.connect([this] {
        m_dirty = true;
        requestLayout();
    }));
}

void ListPage::setRecords(const std::vector<std::string>& recordIds)
{
    if (recordIds == m_recordIds && !m_dirty)
        return;
    m_recordIds = recordIds;
    m_dirty = true;
    requestLayout();
}

void ListPage::catalogChanged()
{
    m_dirty = true;
    requestLayout();
}

void ListPage::addRow(const std::string& recordId)
{
    AppListRow* row = m_content->addChild<AppListRow>(m_store);
    row->setLayoutHints({.fillWidth = true, .preferredHeight = 58});
    row->setRecord(recordId);
    row->onOpened = [this](const std::string& id) { m_store.showRecord(id); };
    m_rows.push_back(row);
}

void ListPage::rebuild()
{
    // The rows of the list go; the headings a page added stay.
    for (AppListRow* row : m_rows)
        delete m_content->takeChild(row).release();
    m_rows.clear();
    for (const std::string& recordId : m_recordIds)
        addRow(recordId);
    m_empty->setVisible(m_recordIds.empty());
}

void ListPage::layout()
{
    const RectF bounds = localRect();
    m_scroll->setGeometry(bounds);
    m_empty->setGeometry(bounds.adjusted(48, 24, -48, -24));
    View::layout();
    if (m_dirty) {
        m_dirty = false;
        rebuild();
        View::layout();
    }
}

void ListPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), Theme::current().background);
}

} // namespace store
