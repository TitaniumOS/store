// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "widgets/appwidgets.h"

#include <cmath>

#include "base/i18n.h"
#include "catalog/catalog.h"
#include "operations/operationmanager.h"
#include "ui/color_provider.h"
#include "ui/icon.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "window/storewindow.h"

using namespace titanium::ui;
using titanium::i18n::tr;

namespace store {

AppIcon::AppIcon(double size)
    : m_size(size)
{
    m_image = addChild<ImageView>();
    m_image->setSmooth(true);
    m_image->setCornerRadius(m_size / 5);
    m_image->setVisible(false);
}

void AppIcon::setIcon(const std::string& icon)
{
    if (icon.empty()) {
        m_image->setVisible(false);
        return;
    }
    m_image->setVisible(true);
    m_image->setSource(icon);
    requestLayout();
}

void AppIcon::layout()
{
    m_image->setGeometry({0, 0, m_size, m_size});
}

void AppIcon::paint(Painter& painter)
{
    // The plate every icon sits on, also behind the ones that never load:
    // the store's own identity for an application without a picture.
    const Theme& theme = Theme::current();
    const RectF plate = localRect();
    painter.fillRoundedRect(plate, plate.width / 5, theme.alternateBackground);
    painter.strokeRoundedRect(plate, plate.width / 5, color(ColorId::Border).withAlpha(0.6));
}

SectionHeading::SectionHeading(std::string text)
{
    setText(std::move(text));
    const Theme& theme = Theme::current();
    setFontSize(theme.fontSize() * 1.15);
    setWeight(600);
}

InstallButton::InstallButton()
{
    m_label = addChild<Label>();
    m_label->setFontSize(Theme::current().fontSize() * 0.95);
    m_progress = addChild<ProgressBar>();
    m_progress->setVisible(false);
    setState(State::Install);
}

void InstallButton::setState(State state, int progress)
{
    m_state = state;
    m_progressValue = progress;
    switch (state) {
    case State::Install:
        m_label->setText(tr("Install"));
        break;
    case State::Open:
        m_label->setText(tr("Open"));
        break;
    case State::Update:
        m_label->setText(tr("Update"));
        break;
    case State::Progress:
        m_label->setText(progress >= 0 ? std::to_string(progress) + "%" : tr("Working"));
        break;
    case State::Unavailable:
        m_label->setText(tr("Unavailable"));
        break;
    }
    m_progress->setVisible(state == State::Progress);
    m_progress->setValue(progress >= 0 ? double(progress) / 100.0 : 0.0);
    m_progress->setIndeterminate(progress < 0);
    requestLayout();
    requestPaint();
}

void InstallButton::setLabel(const std::string& label)
{
    m_label->setText(label);
    requestLayout();
}

void InstallButton::setDestructive(bool destructive)
{
    m_destructive = destructive;
    requestPaint();
}

SizeF InstallButton::sizeHint() const
{
    const SizeF text = m_label->sizeHint();
    return {std::max(96.0, text.width + 28), 30};
}

void InstallButton::layout()
{
    const RectF bounds = localRect();
    const SizeF text = m_label->sizeHint();
    m_label->setGeometry({(bounds.width - text.width) / 2, (bounds.height - text.height) / 2,
                          text.width, text.height});
    if (m_progress->isVisible())
        m_progress->setGeometry({8, bounds.height - 8, bounds.width - 16, 3});
    else
        m_progress->setGeometry({0, 0, 0, 0});
}

void InstallButton::paint(Painter& painter)
{
    const Theme& theme = Theme::current();
    const RectF bounds = localRect();
    const double radius = theme.mediumRadius;
    if (m_state == State::Progress) {
        painter.fillRoundedRect(bounds, radius, theme.alternateBackground);
        return;
    }
    if (m_state == State::Install || m_state == State::Update || m_destructive) {
        // The action that changes the system carries the accent; removal
        // carries the destructive colour.
        const Color fill = m_destructive ? color(ColorId::DestructiveAction) : theme.highlight;
        const Color ink = m_destructive ? Color::rgb(0xFFFFFF) : theme.highlightedText;
        const double pressed = m_pressed && m_hovered ? 0.85 : 1.0;
        painter.fillRoundedRect(bounds, radius, fill.withAlpha(fill.a * pressed));
        m_label->setColor(ink);
    } else {
        painter.fillRoundedRect(bounds, radius,
                                m_hovered ? color(ColorId::ButtonBackgroundHovered)
                                          : color(ColorId::ButtonBackground));
        m_label->setColor(ColorId::Text);
    }
    painter.strokeRoundedRect(bounds, radius, color(ColorId::Border).withAlpha(0.5), 1);
}

void InstallButton::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void InstallButton::pointerLeave()
{
    m_hovered = false;
    requestPaint();
}

void InstallButton::pointerPress(const PointerEvent& event)
{
    if (event.button != MouseButton::Left)
        return;
    m_pressed = true;
    requestPaint();
}

void InstallButton::pointerRelease(const PointerEvent& event)
{
    if (!m_pressed)
        return;
    m_pressed = false;
    requestPaint();
    if (m_state != State::Progress && localRect().contains(event.position) && onClicked)
        onClicked();
}

AppListRow::AppListRow(StoreWindow& store)
    : m_store(store)
{
    m_icon = addChild<AppIcon>(40);
    m_name = addChild<Label>();
    m_name->setWeight(600);
    m_summary = addChild<Label>();
    m_summary->setColor(ColorId::DisabledText);
    m_summary->setElide(Label::Elide::Right);
    m_detail = addChild<Label>();
    m_detail->setColor(ColorId::DisabledText);
    m_detail->setFontSize(Theme::current().smallFontSize());
    m_button = addChild<InstallButton>();
}

void AppListRow::setRecord(const std::string& recordId)
{
    m_recordId = recordId;
    std::shared_ptr<const AppRecord> record = m_store.catalog().byId(recordId);
    if (!record) {
        setVisible(false);
        return;
    }
    setVisible(true);
    m_icon->setIcon(record->icon);
    m_name->setText(record->name);
    m_summary->setText(record->summary);
    std::string detail;
    if (record->installed())
        detail = tr("Installed");
    else if (record->native)
        detail = record->native->repository;
    else if (!record->flatpaks.empty())
        detail = record->flatpaks.front().remote;
    if (record->updateAvailable() && !detail.empty())
        detail += std::string(" · ") + tr("Update available");
    m_detail->setText(detail);
    updateButton();
    requestLayout();
}

void AppListRow::updateButton()
{
    std::shared_ptr<const AppRecord> record = m_store.catalog().byId(m_recordId);
    if (!record)
        return;
    if (m_store.operations().isBusy(m_recordId)) {
        m_button->setState(InstallButton::State::Progress, -1);
        return;
    }
    if (record->updateAvailable())
        m_button->setState(InstallButton::State::Update);
    else if (record->installed())
        m_button->setState(InstallButton::State::Open);
    else if (record->native || !record->flatpaks.empty())
        m_button->setState(InstallButton::State::Install);
    else
        m_button->setState(InstallButton::State::Unavailable);
}

SizeF AppListRow::sizeHint() const
{
    return {100, 58};
}

void AppListRow::layout()
{
    const RectF bounds = localRect();
    const double inset = 12;
    m_icon->setGeometry({inset, (bounds.height - 40) / 2, 40, 40});

    const double textX = inset + 40 + 12;
    const double buttonWidth = m_button->sizeHint().width;
    const double textWidth = std::max(0.0, bounds.width - textX - buttonWidth - inset * 2);

    const SizeF name = m_name->sizeHint();
    const SizeF summary = m_summary->sizeHint();
    const SizeF detail = m_detail->sizeHint();
    double y = (bounds.height - name.height - summary.height - detail.height - 6) / 2;
    if (y < inset / 2)
        y = inset / 2;
    m_name->setGeometry({textX, y, textWidth, name.height});
    m_summary->setGeometry({textX, y + name.height + 1, textWidth, summary.height});
    m_detail->setGeometry({textX, y + name.height + summary.height + 4, textWidth, detail.height});

    const SizeF button = m_button->sizeHint();
    m_button->setGeometry({bounds.width - button.width - inset,
                           (bounds.height - button.height) / 2, button.width, button.height});
}

void AppListRow::paint(Painter& painter)
{
    if (!m_hovered)
        return;
    const Theme& theme = Theme::current();
    painter.fillRoundedRect(localRect().adjusted(4, 2, -4, -2), theme.bigRadius,
                            color(ColorId::Text).withAlpha(theme.darkMode ? 0.05 : 0.04));
}

void AppListRow::pointerEnter()
{
    m_hovered = true;
    requestPaint();
}

void AppListRow::pointerLeave()
{
    m_hovered = false;
    requestPaint();
}

void AppListRow::pointerRelease(const PointerEvent& event)
{
    if (event.button != MouseButton::Left || !localRect().contains(event.position))
        return;
    if (onOpened)
        onOpened(m_recordId);
}

} // namespace store
