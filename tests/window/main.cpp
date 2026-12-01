// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include "ui/application.h"

using namespace titanium::ui;

int main(int argc, char** argv)
{
    testing::InitGoogleTest(&argc, argv);
    // The headless session: no display, the real loop the catalog's
    // sources answer through.
    Application application(argc, argv, Application::Platform::Headless);
    return RUN_ALL_TESTS();
}
