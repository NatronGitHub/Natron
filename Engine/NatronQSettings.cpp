/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "NatronQSettings.h"

#include "Engine/AppManager.h"

NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

QSettings::Format
natronSettingsFormat()
{
    // the test mode has set the path of the INI format to the settings directory of its run
    // (AppManager::loadFromArgs())
    return (appPTR && appPTR->isTestMode()) ? QSettings::IniFormat : QSettings::NativeFormat;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

NatronQSettings::NatronQSettings()
    : QSettings( natronSettingsFormat(), QSettings::UserScope, QString::fromUtf8(NATRON_ORGANIZATION_NAME),
                 QString::fromUtf8(NATRON_APPLICATION_NAME) )
{
    if (appPTR && appPTR->isTestMode()) {
        // nor the system-wide settings (e.g. /etc/xdg/INRIA/Natron.ini), which a UserScope QSettings also reads
        setFallbacksEnabled(false);
    }
}

NATRON_NAMESPACE_EXIT
