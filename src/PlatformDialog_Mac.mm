#import <Cocoa/Cocoa.h>
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= 110000
    #import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#endif

#include "PlatformDialog.h"

#include <dispatch/dispatch.h>

namespace KineticGlyphs {

namespace {

template <typename Fn>
void RunOnMainThread(Fn&& fn) {
    if ([NSThread isMainThread]) {
        fn();
    } else {
        dispatch_sync(dispatch_get_main_queue(), ^{
            fn();
        });
    }
}

} // namespace

bool ShowTextEditDialog(const std::string& initialUtf8, std::string& outUtf8) {
    __block bool confirmed = false;
    __block std::string resultUtf8;

    RunOnMainThread([&]() {
        @autoreleasepool {
            NSAlert* alert = [[NSAlert alloc] init];
            [alert setMessageText:@"KineticGlyphs - Edit Text"];
            [alert setInformativeText:@"Enter the text to render and animate:"];
            [alert addButtonWithTitle:@"OK"];
            [alert addButtonWithTitle:@"Cancel"];
            [alert setAlertStyle:NSAlertStyleInformational];

            NSTextField* textField = [[NSTextField alloc] initWithFrame:NSMakeRect(0, 0, 420, 96)];
            [textField setEditable:YES];
            [textField setSelectable:YES];
            [textField setBezeled:YES];
            [textField setBezelStyle:NSTextFieldSquareBezel];
            [textField setUsesSingleLineMode:NO];
            [[textField cell] setWraps:YES];
            [[textField cell] setScrollable:NO];
            [textField setLineBreakMode:NSLineBreakByWordWrapping];

            NSString* initialStr = [NSString stringWithUTF8String:initialUtf8.c_str()];
            if (!initialStr) {
                initialStr = @"";
            }
            [textField setStringValue:initialStr];

            [alert setAccessoryView:textField];
            [[alert window] setInitialFirstResponder:textField];

            const NSModalResponse response = [alert runModal];
            if (response == NSAlertFirstButtonReturn) {
                NSString* edited = [textField stringValue];
                const char* cstr = [edited UTF8String];
                resultUtf8 = cstr ? std::string(cstr) : std::string();
                confirmed = true;
            }
        }
    });

    if (confirmed) {
        outUtf8 = resultUtf8;
    }
    return confirmed;
}

bool ShowFontFilePickerDialog(const std::string& initialPathUtf8, std::string& outPathUtf8) {
    __block bool confirmed = false;
    __block std::string selectedPath;

    RunOnMainThread([&]() {
        @autoreleasepool {
            NSOpenPanel* panel = [NSOpenPanel openPanel];
            [panel setTitle:@"KineticGlyphs - Select Font File"];
            [panel setCanChooseFiles:YES];
            [panel setCanChooseDirectories:NO];
            [panel setAllowsMultipleSelection:NO];
            [panel setResolvesAliases:YES];

            if (@available(macOS 11.0, *)) {
                NSMutableArray<UTType*>* types = [NSMutableArray array];
                UTType* ttfType = [UTType typeWithFilenameExtension:@"ttf"];
                UTType* otfType = [UTType typeWithFilenameExtension:@"otf"];
                UTType* ttcType = [UTType typeWithFilenameExtension:@"ttc"];
                if (ttfType) [types addObject:ttfType];
                if (otfType) [types addObject:otfType];
                if (ttcType) [types addObject:ttcType];
                if ([types count] > 0) {
                    [panel setAllowedContentTypes:types];
                }
            } else {
                #pragma clang diagnostic push
                #pragma clang diagnostic ignored "-Wdeprecated-declarations"
                [panel setAllowedFileTypes:@[@"ttf", @"otf", @"ttc"]];
                #pragma clang diagnostic pop
            }

            NSString* initialDir = @"/System/Library/Fonts";
            if (!initialPathUtf8.empty()) {
                NSString* nsPath = [NSString stringWithUTF8String:initialPathUtf8.c_str()];
                if (nsPath) {
                    NSString* parent = [nsPath stringByDeletingLastPathComponent];
                    if ([parent length] > 0) {
                        initialDir = parent;
                    }
                }
            }
            [panel setDirectoryURL:[NSURL fileURLWithPath:initialDir isDirectory:YES]];

            if ([panel runModal] == NSModalResponseOK) {
                NSURL* url = [[panel URLs] firstObject];
                if (url) {
                    const char* cstr = [[url path] UTF8String];
                    if (cstr) {
                        selectedPath = std::string(cstr);
                        confirmed = !selectedPath.empty();
                    }
                }
            }
        }
    });

    if (confirmed) {
        outPathUtf8 = selectedPath;
    }
    return confirmed;
}

std::string GetDefaultSystemFontPath() {
    std::string resolved = "/System/Library/Fonts/Helvetica.ttc";
    @autoreleasepool {
        NSFileManager* fm = [NSFileManager defaultManager];
        NSArray<NSString*>* candidates = @[
            @"/System/Library/Fonts/Helvetica.ttc",
            @"/System/Library/Fonts/Supplemental/Arial.ttf",
            @"/Library/Fonts/Arial.ttf",
            @"/System/Library/Fonts/SFNS.ttf"
        ];
        for (NSString* path in candidates) {
            if ([fm fileExistsAtPath:path]) {
                const char* cstr = [path UTF8String];
                if (cstr) {
                    resolved = std::string(cstr);
                    break;
                }
            }
        }
    }
    return resolved;
}

} // namespace KineticGlyphs
