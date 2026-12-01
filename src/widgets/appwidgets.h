// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <functional>
#include <string>

#include "ui/image_view.h"
#include "ui/label.h"
#include "ui/progress_bar.h"
#include "ui/view.h"

namespace store {

namespace ui = titanium::ui;

class StoreWindow;

// An application's icon: whatever the record offers -- a themed name, a
// file path, a remote address -- with the store's own plate behind it, and
// the package icon for records that offer none of them.
class AppIcon : public titanium::ui::View
{
public:
    explicit AppIcon(double size);

    void setIcon(const std::string& icon);

protected:
    void layout() override;
    void paint(titanium::ui::Painter& painter) override;

private:
    double m_size;
    titanium::ui::ImageView* m_image = nullptr;
};

// One section heading of a page.
class SectionHeading : public titanium::ui::Label
{
public:
    SectionHeading(std::string text);
};

// The action button of a record's row and page: Install for what is
// available, Open for what is installed, Update for what is behind, and a
// progress bar while the store works on it, with Remove on the page.
class InstallButton : public titanium::ui::View
{
public:
    enum class State {
        // Install, from the chosen source.
        Install,
        // Open the installed application.
        Open,
        // Update the installed application.
        Update,
        // Working: the operation runs or is queued.
        Progress,
        // Nothing can be done from here.
        Unavailable,
    };

    InstallButton();

    void setState(State state, int progress = -1);
    void setLabel(const std::string& label);
    void setDestructive(bool destructive);

    titanium::ui::SizeF sizeHint() const override;

    std::function<void()> onClicked;

protected:
    bool acceptsPointer() const override { return true; }
    void layout() override;
    void paint(titanium::ui::Painter& painter) override;
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerPress(const titanium::ui::PointerEvent& event) override;
    void pointerRelease(const titanium::ui::PointerEvent& event) override;

private:
    titanium::ui::Label* m_label = nullptr;
    titanium::ui::ProgressBar* m_progress = nullptr;
    State m_state = State::Install;
    int m_progressValue = -1;
    bool m_destructive = false;
    bool m_hovered = false;
    bool m_pressed = false;
};

// One application in a list: its icon, name, one-line summary, and the
// action of the moment.
class AppListRow : public titanium::ui::View
{
public:
    AppListRow(StoreWindow& store);

    // Fills the row for a record; empty for a row that awaits its data.
    void setRecord(const std::string& recordId);
    const std::string& recordId() const { return m_recordId; }

    std::function<void(const std::string& recordId)> onOpened;

protected:
    titanium::ui::SizeF sizeHint() const override;
    bool acceptsPointer() const override { return true; }
    void layout() override;
    void paint(titanium::ui::Painter& painter) override;
    void pointerEnter() override;
    void pointerLeave() override;
    void pointerRelease(const titanium::ui::PointerEvent& event) override;

private:
    void updateButton();

    StoreWindow& m_store;
    std::string m_recordId;
    AppIcon* m_icon = nullptr;
    titanium::ui::Label* m_name = nullptr;
    titanium::ui::Label* m_summary = nullptr;
    titanium::ui::Label* m_detail = nullptr;
    InstallButton* m_button = nullptr;
    bool m_hovered = false;
};

} // namespace store
