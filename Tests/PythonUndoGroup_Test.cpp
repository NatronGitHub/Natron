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

// The undo command of a Python undo group (App.undoGroup(), which only the GUI pushes on an undo stack) undoes and
// redoes an expression set in the group without running Python on its holder-less copies of the knob: the copies
// kept the text of the expression ("2 * 3"), which knobHasState() ran as a function, "2 * 3(time, view)", and printed
// a SyntaxWarning and a TypeError "'int' object is not callable" at each undo and redo (#1899).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/PythonUndoGroup.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

TEST(PythonUndoGroup, ExpressionUndoRunsNoPython)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    // a user parameter, which Python knows (the expression is a function of it)
    const std::string script =
        node->getApp()->getAppIDString() + ".getNode('" + node->getScriptName() + "').createDoubleParam('natronTestPar', 'Par').setValue(1.)\n";
    std::string error, pyOutput;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &pyOutput) ) << error << pyOutput;
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("natronTestPar") );
    ASSERT_TRUE( bool(knob) );

    // what the Python API does in "with app.undoGroup('Expression'): p.setExpression('2 * 3', False)"
    PythonUndoGroupCommand command("Expression");
    command.recordKnob(knob);
    knob->setExpression(0, "2 * 3", false, true);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    ASSERT_DOUBLE_EQ( 6., knob->getValue(0) );

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    command.redo(); // the first redo does nothing: the edits are made
    command.undo();
    const std::string undoneExpression = knob->getExpression(0);
    const double undoneValue = knob->getValue(0);
    command.redo();
    std::string output = testing::internal::GetCapturedStdout();
    output += testing::internal::GetCapturedStderr();

    EXPECT_EQ( std::string(), undoneExpression ) << "undo removes the expression";
    EXPECT_DOUBLE_EQ( 1., undoneValue ) << "undo gives back the value";
    EXPECT_EQ( std::string("2 * 3"), knob->getExpression(0) ) << "redo sets the expression again";
    EXPECT_DOUBLE_EQ( 6., knob->getValue(0) );
    EXPECT_EQ( std::string::npos, output.find("not callable") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Error") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Warning") ) << output;
}

// The reverse: undo of a group that removed an expression sets it back from its own record (the copies of the knob
// have no expressions), and redo removes it again, without Python output either (#1899)
TEST(PythonUndoGroup, ExpressionRemovalUndoRunsNoPython)
{
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(node) );
    const std::string script =
        node->getApp()->getAppIDString() + ".getNode('" + node->getScriptName() + "').createDoubleParam('natronTestPar', 'Par').setValue(1.)\n";
    std::string error, pyOutput;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &pyOutput) ) << error << pyOutput;
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("natronTestPar") );
    ASSERT_TRUE( bool(knob) );
    knob->setExpression(0, "2 * 3", false, true);
    ASSERT_DOUBLE_EQ( 6., knob->getValue(0) );

    // what "with app.undoGroup('Remove'): p.setExpression('', False)" does
    PythonUndoGroupCommand command("Remove");
    command.recordKnob(knob);
    knob->clearExpression(0, true);
    command.finish();
    ASSERT_FALSE( command.isEmpty() );
    ASSERT_DOUBLE_EQ( 1., knob->getValue(0) );

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    command.redo(); // the first redo does nothing
    command.undo();
    const std::string undoneExpression = knob->getExpression(0);
    const double undoneValue = knob->getValue(0);
    command.redo();
    std::string output = testing::internal::GetCapturedStdout();
    output += testing::internal::GetCapturedStderr();

    EXPECT_EQ( std::string("2 * 3"), undoneExpression ) << "undo sets the expression back";
    EXPECT_DOUBLE_EQ( 6., undoneValue );
    EXPECT_EQ( std::string(), knob->getExpression(0) ) << "redo removes it again";
    EXPECT_DOUBLE_EQ( 1., knob->getValue(0) );
    EXPECT_EQ( std::string::npos, output.find("not callable") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Error") ) << output;
    EXPECT_EQ( std::string::npos, output.find("Warning") ) << output;
}
