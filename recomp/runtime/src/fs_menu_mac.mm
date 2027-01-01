// The menu bar of macOS, with the items of fs_menu_items.cpp. SDL makes the program's own menu (About, Settings,
// Quit) and the Window menu; ours go between them.
#include "fs_menu.h"

#import <Cocoa/Cocoa.h>

#include <algorithm>
#include <functional>
#include <utility>

// Holds what an item does.
@interface FsMenuAction : NSObject {
@public
    std::function<void()> run;
}
- (void)choose:(id)sender;
@end

@implementation FsMenuAction
- (void)choose:(id)sender {
    (void)sender;
    if (run) FsMenu::RunLater(run);
}
@end

// Fills a menu each time it is opened, so its marks are right.
@interface FsMenuFiller : NSObject <NSMenuDelegate>
@end

namespace {

NSString* Text(const std::string& text) { return [NSString stringWithUTF8String:text.c_str()]; }

NSMenuItem* ActionItem(NSString* title, std::function<void()> run) {
    FsMenuAction* action = [[FsMenuAction alloc] init];
    action->run = std::move(run);
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:@selector(choose:) keyEquivalent:@""];
    item.target = action;
    item.representedObject = action; // the item keeps it alive; `target` does not
    return item;
}

void Fill(NSMenu* menu, const std::vector<FsMenu::Item>& items) {
    [menu removeAllItems];
    menu.autoenablesItems = NO;
    for (const FsMenu::Item& entry : items) {
        if (entry.separator()) {
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
        }
        NSString* title = Text(FsMenu::PlainLabel(entry.label));
        NSMenuItem* item = ActionItem(title, entry.run);
        item.enabled = entry.enabled;
        item.state = entry.mark == FsMenu::Item::Mark::None ? NSControlStateValueOff : NSControlStateValueOn;
        if (entry.mark == FsMenu::Item::Mark::Bullet) {
            item.onStateImage = [NSImage imageNamed:NSImageNameMenuMixedStateTemplate];
            if (@available(macOS 11.0, *)) {
                item.onStateImage = [NSImage imageWithSystemSymbolName:@"circle.fill" accessibilityDescription:nil];
                item.onStateImage.size = NSMakeSize(6, 6);
            }
        }
        if (!entry.items.empty()) {
            item.action = nullptr;
            item.submenu = [[NSMenu alloc] initWithTitle:title];
            Fill(item.submenu, entry.items);
        }
        [menu addItem:item];
    }
}

FsMenuFiller* g_filler = nil;

// SDL puts "Toggle Full Screen" in the Window menu, and macOS adds one of its own.
void KeepOneFullScreenItem(NSMenu* menu) {
    bool found = false;
    for (NSMenuItem* item in [menu.itemArray copy]) {
        if (item.action != @selector(toggleFullScreen:)) continue;
        if (found) [menu removeItem:item];
        found = true;
    }
}

} // namespace

@implementation FsMenuFiller
- (void)menuNeedsUpdate:(NSMenu*)menu {
    if (menu == NSApp.windowsMenu) return KeepOneFullScreenItem(menu);
    for (const FsMenu::Item& entry : FsMenu::Bar()) {
        if ([Text(FsMenu::PlainLabel(entry.label)) isEqualToString:menu.title]) Fill(menu, entry.items);
    }
}
@end

namespace FsMenu {

void InstallNativeBar() {
    if (g_filler != nil || NSApp.mainMenu == nil) return;
    g_filler = [[FsMenuFiller alloc] init];
    UseSystemBar();
    NSInteger at = 1; // after the program's own menu
    for (const Item& entry : Bar()) {
        NSString* title = Text(PlainLabel(entry.label));
        NSMenu* menu = [[NSMenu alloc] initWithTitle:title];
        menu.delegate = g_filler;
        Fill(menu, entry.items);
        NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title action:nullptr keyEquivalent:@""];
        item.submenu = menu;
        [NSApp.mainMenu insertItem:item atIndex:std::min<NSInteger>(at++, NSApp.mainMenu.numberOfItems)];
    }
    KeepOneFullScreenItem(NSApp.windowsMenu);
    if (NSApp.windowsMenu.delegate == nil) NSApp.windowsMenu.delegate = g_filler; // macOS can add it later
    // SDL leaves Settings (Command+comma) without an action, and its About window knows nothing of the game.
    NSMenu* own = NSApp.mainMenu.numberOfItems > 0 ? [NSApp.mainMenu itemAtIndex:0].submenu : nil;
    for (NSMenuItem* item in own.itemArray) {
        const bool settings = [item.keyEquivalent isEqualToString:@","];
        const bool about = item.action == @selector(orderFrontStandardAboutPanel:);
        if (!settings && !about) continue;
        FsMenuAction* action = [[FsMenuAction alloc] init];
        action->run = settings ? std::function<void()>(OpenOptions) : std::function<void()>(OpenAbout);
        item.target = action;
        item.action = @selector(choose:);
        item.representedObject = action;
        item.enabled = YES;
    }
}

} // namespace FsMenu
