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

#ifndef Gui_GPUApiOrderEdit_h
#define Gui_GPUApiOrderEdit_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QWidget>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/EngineFwd.h"
#include "Engine/GPUApiOrder.h"

#include "Gui/GuiFwd.h"

class QCheckBox;
class QListWidget;

NATRON_NAMESPACE_ENTER

/**
 * @brief The editor of a GPU API order (GPUApiList): the four GPU APIs and the CPU, on every computer, which the Up and
 * Down buttons, or Ctrl+Up and Ctrl+Down in the list, move. An edited list names them all.
 *
 * Two states, which may both apply, and whose tooltips say why:
 * - struck out: not used (GPUApiOrder::allows()), as it is below the CPU, or as the list of a script doesn't name it;
 * - grey and in italics (for a plug-in or a node): the plug-in doesn't support it, or this computer can't render with it.
 *
 * For a plug-in or a node, a checkbox selects the order of the level above (an empty list).
 **/
class GPUApiOrderEdit
    : public QWidget
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:
    /// inheritLabel: the text of the checkbox, no checkbox if it is empty
    GPUApiOrderEdit(const QString& inheritLabel, QWidget* parent);

    /// The plug-in whose order is edited, none for the order of all the nodes, and whether it can render on the CPU (a
    /// node may differ from its plug-in)
    void setPlugin(const Plugin* plugin, bool canRenderOnCPU);

    /// the list to edit, and the one of the level above, shown when list is empty
    void setOrder(const std::string& list, const std::string& inherited);

    std::string getOrder() const
    {
        return _order;
    }

    /// list as a text, without the entries that plugin can't render with on this computer: "OpenCL, CPU (not used: CUDA)"
    static QString toText(const std::string& list, const Plugin* plugin);

Q_SIGNALS:

    /// the user changed the list
    void orderEdited();

private Q_SLOTS:

    void onInheritClicked(bool inherit);
    void onUpClicked();
    void onDownClicked();
    void refreshButtons();

private:
    virtual void changeEvent(QEvent* event) OVERRIDE FINAL;
    virtual bool eventFilter(QObject* watched, QEvent* event) OVERRIDE FINAL;
    /// the list that is shown
    const std::string& shownList() const;
    void refresh();
    void moveCurrent(int delta);

    const Plugin* _plugin = nullptr;
    bool _canRenderOnCPU = true;
    std::string _order, _inherited;
    QCheckBox* _inherit = nullptr;
    QListWidget* _list;
    Button* _up;
    Button* _down;
};

NATRON_NAMESPACE_EXIT

#endif // Gui_GPUApiOrderEdit_h
