/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#include "Gui/Gui.h"

#include <QtGlobal> // for Q_OS_*
#ifdef Q_OS_DARWIN

#include <QGuiApplication>
#include <QWidget>
#include <QWindow>

#include <AppKit/NSAppearance.h>
#include <AppKit/NSApplication.h>
#include <AppKit/NSView.h>
#include <AppKit/NSWindow.h>
#include <Foundation/Foundation.h>
#include <objc/runtime.h>

//See:
//- https://trac.macports.org/ticket/43283
//- https://code.google.com/p/chromiumembedded/source/browse/trunk/cef3/include/cef_application_mac.h
//- https://code.google.com/p/chromiumembedded/source/browse/trunk/cef3/tests/cefclient/cefclient_osr_widget_mac.mm?spec=svn1751&r=1751
// Note that in the following declarations, only backingScaleFactor is necessary,
// but we may need them in the future.

// Forward declarations for APIs that are part of the 10.7 SDK. This will allow
// using them when building with the 10.6 SDK.
#if !defined(MAC_OS_X_VERSION_10_7) || \
    MAC_OS_X_VERSION_MAX_ALLOWED < MAC_OS_X_VERSION_10_7
#import <Cocoa/Cocoa.h>

/* *INDENT-OFF* */
enum {
  NSEventPhaseNone        = 0, // event not associated with a phase.
  NSEventPhaseBegan       = 0x1 << 0,
  NSEventPhaseStationary  = 0x1 << 1,
  NSEventPhaseChanged     = 0x1 << 2,
  NSEventPhaseEnded       = 0x1 << 3,
  NSEventPhaseCancelled   = 0x1 << 4,
};
/* *INDENT-ON* */
typedef NSUInteger NSEventPhase;

@interface NSEvent (LionSDK)
+ (BOOL)isSwipeTrackingFromScrollEventsEnabled;

- (NSEventPhase)phase;
- (CGFloat)scrollingDeltaX;
- (CGFloat)scrollingDeltaY;
- (BOOL)isDirectionInvertedFromDevice;
@end

@interface NSScreen (LionSDK)
- (CGFloat)backingScaleFactor;
- (NSRect)convertRectToBacking:(NSRect)aRect;
@end

@interface NSWindow (LionSDK)
- (CGFloat)backingScaleFactor;
@end

@interface NSView (NSOpenGLSurfaceResolutionLionAPI)
- (void)setWantsBestResolutionOpenGLSurface:(BOOL)flag;
@end

@interface NSView (LionAPI)
- (NSSize)convertSizeToBacking:(NSSize)aSize;
- (NSRect)convertRectToBacking:(NSRect)aRect;
- (NSRect)convertRectFromBacking:(NSRect)aRect;
@end

#if 0
static NSString* const NSWindowDidChangeBackingPropertiesNotification =
    @"NSWindowDidChangeBackingPropertiesNotification";
static NSString* const NSBackingPropertyOldScaleFactorKey =
    @"NSBackingPropertyOldScaleFactorKey";
#endif

#endif  // MAC_OS_X_VERSION_10_7

NATRON_NAMESPACE_ENTER

#if OBJC_OLD_DISPATCH_PROTOTYPES != 1
void
QtMac::setupDockClickHandler(void (*dockClickHandler)(void)) {
    Class delClass = (Class)[[[NSApplication sharedApplication] delegate] class];
    SEL shouldHandle = sel_registerName("applicationShouldHandleReopen:hasVisibleWindows:");
    class_replaceMethod(delClass, shouldHandle, (IMP)dockClickHandler, "B@:");
}
#endif

SystemColorScheme
QtMac::systemColorScheme()
{
    // the effective appearance follows "Appearance" in the System Settings (Light, Dark or Auto)
    NSAppearanceName name = [[NSApp effectiveAppearance] bestMatchFromAppearancesWithNames:@[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]];
    if (!name) {
        return SystemColorScheme::Unknown;
    }

    return [name isEqualToString:NSAppearanceNameDarkAqua] ? SystemColorScheme::Dark : SystemColorScheme::Light;
}

void
QtMac::ignorePersistentUIState()
{
    // After a crash, macOS asks whether to reopen the windows with a modal alert, which would
    // block a script or a test. Set ApplePersistenceIgnoreState in the registration domain:
    // it is not saved in the preferences, and a value set by the user takes precedence.
    /* *INDENT-OFF* */
    [[NSUserDefaults standardUserDefaults] registerDefaults:@{ @"ApplePersistenceIgnoreState": @YES }];
    /* *INDENT-ON* */
}

void
QtMac::setupGuiTestNoFocus()
{
    NSApplication* app = [NSApplication sharedApplication];
    // At launch, AppKit activates the application when it handles the "open application" Apple
    // event (-[NSApplication _reopenWindowsAsNecessaryIncludingRestorableState:...]), before
    // NSApplicationDidFinishLaunchingNotification, whatever the activation policy, except for a
    // "prohibited" application, which can't be activated.
    [app setActivationPolicy:NSApplicationActivationPolicyProhibited];
    // Once launched, become an accessory application: its windows are shown normally, it has no
    // Dock icon (so no Dock bounce), and macOS doesn't activate it by itself.
    if ([[NSRunningApplication currentApplication] isFinishedLaunching]) {
        [app setActivationPolicy:NSApplicationActivationPolicyAccessory];
    } else {
        __block id observer = nil;
        /* *INDENT-OFF* */
        observer = [[NSNotificationCenter defaultCenter] addObserverForName:NSApplicationDidFinishLaunchingNotification
                                                                     object:app
                                                                      queue:[NSOperationQueue mainQueue]
                                                                 usingBlock:^(NSNotification*) {
            [[NSNotificationCenter defaultCenter] removeObserver:observer];
            dispatch_async(dispatch_get_main_queue(), ^{
                [[NSApplication sharedApplication] setActivationPolicy:NSApplicationActivationPolicyAccessory];
            });
        }];
        /* *INDENT-ON* */
    }
    // no "reopen the windows?" alert after a crash, which would open behind the other applications
    ignorePersistentUIState();
    // A background application whose windows are hidden by other windows gets App Nap: its timers
    // and its rendering are throttled. Keep it running at full speed (the activity is never ended:
    // it lasts as long as the process).
    static id activity = nil;
    if (!activity) {
        /* *INDENT-OFF* */
        activity = [[[NSProcessInfo processInfo] beginActivityWithOptions:(NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical)
                                                                   reason:@"Natron GUI test"] retain];
        /* *INDENT-ON* */
    }
}

void
QtMac::updateKeyWindowAfterModalDialog(QWidget* window)
{
    // When a modal dialog closes, AppKit makes the next window, here the dialog's parent, the key window as the
    // dialog's window is ordered out, while Qt still blocks the parent for the dialog's modality: Qt drops that
    // activation and has no active window afterwards (QApplication::activeWindow() and focusWidget() are null, so
    // no widget gets the focus events of the mouse or of a click). QWidget::activateWindow() then does nothing either:
    // the window is already the key one, and AppKit sends no notification for it. Send it again, now that the
    // modality has ended, as AppKit sends it when a window becomes key.
    if ( !window || !window->isWindow() || !window->windowHandle() || (QGuiApplication::focusWindow() == window->windowHandle()) ) {
        return;
    }
    NSView* view = reinterpret_cast<NSView*>( window->winId() );
    NSWindow* nsWindow = [view window];
    if ( !nsWindow || ![nsWindow isKeyWindow] ) {
        return;
    }
    [[NSNotificationCenter defaultCenter] postNotificationName:NSWindowDidBecomeKeyNotification object:nsWindow];
}

NATRON_NAMESPACE_EXIT

#endif
