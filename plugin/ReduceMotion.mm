// MIT License - Copyright (c) fintonlabs.com
#import <AppKit/AppKit.h>
bool systemReducesMotion();
bool systemReducesMotion() { return [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]; }
