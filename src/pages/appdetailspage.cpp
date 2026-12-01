// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/appdetailspage.h"

#include <cstdio>
#include <memory>

#include "base/i18n.h"
#include "catalog/apprecord.h"
#include "catalog/catalog.h"
#include "operations/operationmanager.h"
#include "ui/button.h"
#include "ui/image_view.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

namespace {

// One line of the page's facts: a label and its value.
class FactRow : public View
{
public:
    FactRow(std::string label, std::string value)
    {
        m_label = addChild<Label>(std::move(label));
        m_label->setColor(ColorId::DisabledText);
        m_value = addChild<Label>(std::move(value));
        m_value->setElide(Label::Elide::Right);
    }

protected:
    SizeF sizeHint() const override
    {
        const SizeF label = m_label->sizeHint();
        const SizeF value = m_value->sizeHint();
        return {100, std::max(label.height, value.height) + 2};
    }

    void layout() override
    {
        const RectF bounds = localRect();
        const double labelWidth = 110;
        const SizeF label = m_label->sizeHint();
        const SizeF value = m_value->sizeHint();
        m_label->setGeometry({0, (bounds.height - label.height) / 2, labelWidth, label.height});
        m_value->setGeometry({labelWidth, (bounds.height - value.height) / 2,
                              std::max(0.0, bounds.width - labelWidth), value.height});
    }

private:
    Label* m_label = nullptr;
    Label* m_value = nullptr;
};

// One screenshot: the file the metadata named, kept to the column's width
// with its own rounded corners.
class Screenshot : public View
{
public:
    explicit Screenshot(const std::string& path)
    {
        m_image = addChild<ImageView>();
        m_image->setSource(path);
        m_image->setFillMode(ImageView::FillMode::PreserveAspectFit);
        m_image->setCornerRadius(Theme::current().smallRadius);
        m_image->setSmooth(true);
    }

protected:
    SizeF sizeHint() const override
    {
        // The shape the column asks for: as wide as it is, a hand's height.
        return {100, 220};
    }

    void layout() override
    {
        m_image->setGeometry(localRect());
    }

    void paint(Painter& painter) override
    {
        const Theme& theme = Theme::current();
        painter.fillRoundedRect(localRect(), theme.smallRadius, theme.secondBackground);
    }

private:
    ImageView* m_image = nullptr;
};

} // namespace

AppDetailsPage::AppDetailsPage(StoreWindow& store)
    : m_store(store)
{
    m_scroll = addChild<ScrollView>();
    m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .stretch = 1});
    m_content = m_scroll->setContent<Column>();
    m_content->setMargins(Margins{0, 10, 0, 24});
    m_content->setSpacing(4);

    m_subscriptions.push_back(m_store.catalog().changed.connect([this] {
        m_dirty = true;
        requestLayout();
    }));
    m_subscriptions.push_back(m_store.operations().changed.connect([this] {
        m_dirty = true;
        requestLayout();
    }));
}

void AppDetailsPage::setRecord(const std::string& recordId)
{
    if (m_recordId == recordId)
        return;
    m_recordId = recordId;
    refresh();
}

void AppDetailsPage::refresh()
{
    for (View* view : m_dynamic)
        delete m_content->takeChild(view).release();
    m_dynamic.clear();

    std::shared_ptr<const AppRecord> record = m_store.catalog().byId(m_recordId);
    if (!record)
        return;

    // The header: the application's icon, its name, its developer, its
    // one-line summary, and the actions of the moment.
    Row* header = m_content->addChild<Row>();
    header->setMargins(Margins{8, 6, 8, 10});
    header->setSpacing(14);
    AppIcon* icon = header->addChild<AppIcon>(80);
    icon->setIcon(record->icon);
    Column* identity = header->addChild<Column>();
    identity->setSpacing(1);
    Label* name = identity->addChild<Label>(record->name);
    name->setWeight(600);
    name->setFontSize(Theme::current().fontSize() * 1.25);
    if (!record->developer.empty()) {
        Label* developer = identity->addChild<Label>(record->developer);
        developer->setColor(ColorId::DisabledText);
    }
    Row* actions = identity->addChild<Row>();
    actions->setSpacing(8);
    actions->setMargins(Margins{0, 6, 0, 0});
    InstallButton* primary = actions->addChild<InstallButton>();
    const bool busy = m_store.operations().isBusy(record->id);
    if (busy) {
        int progress = -1;
        for (const OperationManager::Task& task : m_store.operations().tasks()) {
            if (task.recordId == record->id && task.state == OperationManager::Task::State::Running)
                progress = task.progress;
        }
        primary->setState(InstallButton::State::Progress, progress);
    } else if (record->updateAvailable()) {
        primary->setState(InstallButton::State::Update);
    } else if (record->installed()) {
        primary->setState(InstallButton::State::Open);
    } else if (record->native || !record->flatpaks.empty()) {
        primary->setState(InstallButton::State::Install);
    } else {
        primary->setState(InstallButton::State::Unavailable);
    }
    primary->onClicked = [this, id = record->id] { m_store.primaryAction(id); };
    if (record->installed() && !busy) {
        Button* remove = actions->addChild<Button>(tr("Remove"));
        remove->onClicked = [this, id = record->id] { m_store.removeRecord(id); };
    }
    m_dynamic.push_back(header);

    // The facts the sources carry.
    Column* facts = m_content->addChild<Column>();
    facts->setMargins(Margins{8, 0, 8, 8});
    facts->setSpacing(2);
    const auto addFact = [&facts, this](const std::string& label, const std::string& value) {
        if (value.empty())
            return;
        FactRow* row = facts->addChild<FactRow>(label, value);
        row->setLayoutHints({.fillWidth = true, .preferredHeight = -1});
        m_dynamic.push_back(row);
    };
    if (record->installed())
        addFact(tr("Installed version"),
                !record->installedVersion.empty() ? record->installedVersion
                     : !record->installedFlatpakBranch.empty() ? record->installedFlatpakBranch
                                                               : tr("Yes"));
    if (!record->installed() && record->native && !record->native->version.empty())
        addFact(tr("Version"), record->native->version);
    if (!record->nativeCandidateVersion.empty() && record->nativeUpdate)
        addFact(tr("Available version"), record->nativeCandidateVersion);
    if (!record->license.empty())
        addFact(tr("License"), record->license);
    if (!record->homepage.empty())
        addFact(tr("Website"), record->homepage);
    if (record->native && record->native->installedSize > 0)
        addFact(tr("Installed size"), bytes(record->native->installedSize));
    if (!record->flatpaks.empty()) {
        std::string remotes;
        for (const AppRecord::Flatpak& flatpak : record->flatpaks) {
            if (!remotes.empty())
                remotes += ", ";
            remotes += flatpak.remote;
        }
        addFact(tr("Flatpak"), remotes);
    }
    if (!facts->children().empty())
        m_dynamic.push_back(facts);

    // The description, paragraph by paragraph.
    if (!record->description.empty()) {
        auto* descriptionHeading = m_content->addChild<SectionHeading>(tr("About"));
        m_dynamic.push_back(descriptionHeading);
        size_t start = 0;
        std::string text = record->description;
        while (start <= text.size()) {
            size_t end = text.find("\n\n", start);
            const std::string paragraph =
                    text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            std::string folded;
            for (char c : paragraph) {
                if (c != '\n')
                    folded += c;
                else if (!folded.empty() && folded.back() != ' ')
                    folded += ' ';
            }
            if (!folded.empty()) {
                Label* paragraphLabel = m_content->addChild<Label>(folded);
                paragraphLabel->setWrap(true);
                paragraphLabel->setLayoutHints({.fillWidth = true, .margins = Margins{8, 2, 8, 2}});
                m_dynamic.push_back(paragraphLabel);
            }
            if (end == std::string::npos)
                break;
            start = end + 2;
        }
    }

    // The screenshots, as far as their files are on the machine.
    size_t screenshots = 0;
    for (const std::string& path : record->screenshots) {
        if (screenshots >= 6 || path.empty() || path.find('/') == std::string::npos)
            continue;
        if (screenshots == 0) {
            auto* heading = m_content->addChild<SectionHeading>(tr("Screenshots"));
            m_dynamic.push_back(heading);
        }
        auto* shot = m_content->addChild<Screenshot>(path);
        shot->setLayoutHints({.fillWidth = true, .preferredHeight = 220});
        m_dynamic.push_back(shot);
        ++screenshots;
    }
}

std::string AppDetailsPage::bytes(uint64_t value)
{
    static const char* units[] = {"B", "kB", "MB", "GB"};
    double size = double(value);
    int unit = 0;
    while (size >= 1000 && unit < 3) {
        size /= 1000;
        ++unit;
    }
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%.1f %s", size, units[unit]);
    return buffer;
}

void AppDetailsPage::layout()
{
    View::layout();
    if (m_dirty) {
        m_dirty = false;
        refresh();
        View::layout();
    }
}

void AppDetailsPage::paint(Painter& painter)
{
    painter.fillRect(localRect(), Theme::current().background);
}

} // namespace store
