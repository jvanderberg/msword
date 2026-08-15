/* AppKit presentation for the Win16 HMENU model owned by wb_menu.c.
 * The model and WM_COMMAND dispatch remain platform-neutral; this file only
 * mirrors it into the process-wide macOS menu bar for headed builds. */

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

struct WBWindow;
struct WBMenu;
extern int WBUseNativeMenu(void);

#define MF_GRAYED 0x00000001u
#define MF_DISABLED 0x00000002u
#define MF_CHECKED 0x00000008u
#define MF_SEPARATOR 0x00000800u

extern int WBMenuNativeCount(void *menu);
extern const char *WBMenuNativeText(void *menu, int index);
extern unsigned WBMenuNativeFlags(void *menu, int index);
extern unsigned WBMenuNativeCommand(void *menu, int index);
extern void *WBMenuNativeSubmenu(void *menu, int index);
extern void WBMenuNativePrepare(void *owner, void *root, void *popup,
                                int top_index);
extern void WBMenuNativeInvoke(void *owner, unsigned command);
extern void WBMenuNativeClose(void *owner);

@interface WBMacMenuDelegate : NSObject <NSMenuDelegate>
@property(nonatomic, assign) void *owner;
@property(nonatomic, assign) void *root;
@property(nonatomic, assign) void *model;
@property(nonatomic, assign) int topIndex;
- (void)refresh:(NSMenu *)menu;
- (void)performWordAbout:(id)sender;
@end

static WBMacMenuDelegate *g_bridge;
static NSMenu *g_word_main_menu;
static BOOL g_preparing;

static NSString *WBMacMenuTitle(const char *source) {
    unsigned char clean[256];
    int si = 0, di = 0;
    if (source == NULL) return @"";
    while (source[si] != '\0' && di < (int)sizeof(clean) - 1) {
        unsigned char ch = (unsigned char)source[si++];
        if (ch == '\t') break;
        /* Word prefixes the right-justified Help title with backspace, while
         * using backspace after ordinary item labels as the shortcut-column
         * delimiter. Preserve that distinction when translating to AppKit. */
        if (ch == '\b') {
            if (di == 0) continue;
            break;
        }
        if (ch == '&') {
            if (source[si] == '&') ++si;
            else continue;
        }
        if (ch >= 0x20) clean[di++] = ch;
    }
    clean[di] = 0;
    NSString *result = [[NSString alloc]
        initWithBytes:clean length:(NSUInteger)di
        encoding:NSWindowsCP1252StringEncoding];
    return result ?: @"";
}

static NSString *WBMacKeyEquivalent(NSString *title, BOOL *shift) {
    NSString *name = [title stringByTrimmingCharactersInSet:
        [NSCharacterSet whitespaceCharacterSet]];
    while ([name hasSuffix:@"."] || [name hasSuffix:@"…"])
        name = [name substringToIndex:name.length - 1];
    NSDictionary<NSString *, NSString *> *keys = @{
        @"New" : @"n", @"Open" : @"o", @"Close" : @"w",
        @"Save" : @"s", @"Print" : @"p", @"Undo" : @"z",
        @"Cut" : @"x", @"Copy" : @"c", @"Paste" : @"v",
        @"Select All" : @"a", @"Find" : @"f", @"Search" : @"f",
        @"Bold" : @"b",
        @"Italic" : @"i", @"Underline" : @"u"
    };
    if ([name caseInsensitiveCompare:@"Save As"] == NSOrderedSame) {
        *shift = YES;
        return @"s";
    }
    /* Word changes this label to "Undo Typing" while preparing the Edit
     * menu. The key equivalent is a command property, not part of the label. */
    if ([name rangeOfString:@"Undo"
                    options:NSCaseInsensitiveSearch].location != NSNotFound)
        return @"z";
    for (NSString *candidate in keys) {
        if ([name caseInsensitiveCompare:candidate] == NSOrderedSame)
            return keys[candidate];
    }
    return @"";
}

static NSMenu *WBMacBuildMenu(WBMacMenuDelegate *delegate, void *model,
                              int topIndex);

static BOOL WBMacFindAboutCommand(void *model, unsigned *command) {
    int count = WBMenuNativeCount(model);
    for (int i = 0; i < count; ++i) {
        void *child = WBMenuNativeSubmenu(model, i);
        if (child != NULL && WBMacFindAboutCommand(child, command))
            return YES;
        if (child == NULL) {
            NSString *title = WBMacMenuTitle(WBMenuNativeText(model, i));
            if ([title rangeOfString:@"About"
                             options:NSCaseInsensitiveSearch].location == 0) {
                *command = WBMenuNativeCommand(model, i);
                return YES;
            }
        }
    }
    return NO;
}

static void WBMacPopulateMenu(NSMenu *native, WBMacMenuDelegate *delegate,
                              void *model, int topIndex) {
    int i, count = WBMenuNativeCount(model);
    [native removeAllItems];
    for (i = 0; i < count; ++i) {
        unsigned flags = WBMenuNativeFlags(model, i);
        void *child = WBMenuNativeSubmenu(model, i);
        if (flags & MF_SEPARATOR) {
            [native addItem:[NSMenuItem separatorItem]];
            continue;
        }
        NSString *title = WBMacMenuTitle(WBMenuNativeText(model, i));
        if ([title caseInsensitiveCompare:@"Printer Setup..."] == NSOrderedSame ||
            [title caseInsensitiveCompare:@"Printer Setup…"] == NSOrderedSame)
            title = @"Page Setup…";
        if (title.length == 0) continue; /* bitmap/system-menu artifacts */
        /* These commands live in the application menu on macOS. Their
         * original Word command IDs remain the targets of About and Quit. */
        if ([title caseInsensitiveCompare:@"Exit"] == NSOrderedSame ||
            [title rangeOfString:@"About"
                          options:(NSCaseInsensitiveSearch |
                                   NSAnchoredSearch)].location != NSNotFound)
            continue;
        BOOL shift = NO;
        NSString *key = child ? @"" : WBMacKeyEquivalent(title, &shift);
        NSMenuItem *item = [[NSMenuItem alloc]
            initWithTitle:title
                   action:child ? NULL : @selector(performWordCommand:)
            keyEquivalent:key];
        if (shift)
            item.keyEquivalentModifierMask = NSEventModifierFlagCommand |
                                             NSEventModifierFlagShift;
        item.enabled = (flags & (MF_GRAYED | MF_DISABLED)) == 0;
        item.state = (flags & MF_CHECKED) ? NSControlStateValueOn
                                          : NSControlStateValueOff;
        if (child != NULL) {
            item.submenu = WBMacBuildMenu(delegate, child, topIndex);
        } else {
            item.target = delegate;
            item.tag = (NSInteger)WBMenuNativeCommand(model, i);
        }
        [native addItem:item];
    }
}

static NSMenu *WBMacBuildMenu(WBMacMenuDelegate *parent, void *model,
                              int topIndex) {
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@""];
    WBMacMenuDelegate *delegate = [WBMacMenuDelegate new];
    delegate.owner = parent.owner;
    delegate.root = parent.root;
    delegate.model = model;
    delegate.topIndex = topIndex;
    menu.autoenablesItems = NO;
    menu.delegate = delegate;
    /* NSMenu does not retain its delegate. Keep it alive through an
     * associated represented object on the first owning menu item later;
     * for this process-lifetime menu tree, the bridge owns delegates. */
    objc_setAssociatedObject(menu, @selector(refresh:), delegate,
                             OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    WBMacPopulateMenu(menu, delegate, model, topIndex);
    return menu;
}

@implementation WBMacMenuDelegate
- (void)performWordCommand:(NSMenuItem *)sender {
    WBMenuNativeInvoke(self.owner, (unsigned)sender.tag);
}
- (void)performWordQuit:(id)sender {
    (void)sender;
    unsigned command = 0;
    if (self.root != NULL) {
        int count = WBMenuNativeCount(self.root);
        for (int i = 0; i < count && command == 0; ++i) {
            void *submenu = WBMenuNativeSubmenu(self.root, i);
            int childCount = WBMenuNativeCount(submenu);
            for (int child = 0; child < childCount; ++child) {
                NSString *title = WBMacMenuTitle(
                    WBMenuNativeText(submenu, child));
                if ([title caseInsensitiveCompare:@"Exit"] == NSOrderedSame)
                    command = WBMenuNativeCommand(submenu, child);
            }
        }
    }
    if (command != 0) WBMenuNativeInvoke(self.owner, command);
    else WBMenuNativeClose(self.owner);
}
- (void)performWordAbout:(id)sender {
    (void)sender;
    unsigned command = 0;
    if (self.root != NULL && WBMacFindAboutCommand(self.root, &command))
        WBMenuNativeInvoke(self.owner, command);
}
- (void)menuWillOpen:(NSMenu *)menu {
    g_preparing = YES;
    WBMenuNativePrepare(self.owner, self.root, self.model, self.topIndex);
    g_preparing = NO;
    [self refresh:menu];
}
- (void)refresh:(NSMenu *)menu {
    WBMacPopulateMenu(menu, self, self.model, self.topIndex);
}
@end

static NSMenu *WBMacApplicationMenu(void) {
    NSString *appName = @"Microsoft Word 1.1a";
    NSMenu *menu = [[NSMenu alloc] initWithTitle:appName];
    NSMenuItem *about = [menu
        addItemWithTitle:[@"About " stringByAppendingString:appName]
                  action:@selector(performWordAbout:)
           keyEquivalent:@""];
    about.target = g_bridge;
    [menu addItem:[NSMenuItem separatorItem]];
    NSMenuItem *services = [[NSMenuItem alloc] initWithTitle:@"Services"
                                                       action:NULL
                                                keyEquivalent:@""];
    services.submenu = [[NSMenu alloc] initWithTitle:@"Services"];
    [NSApp setServicesMenu:services.submenu];
    [menu addItem:services];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItemWithTitle:[@"Hide " stringByAppendingString:appName]
                    action:@selector(hide:)
             keyEquivalent:@"h"];
    NSMenuItem *hideOthers = [menu addItemWithTitle:@"Hide Others"
                                             action:@selector(hideOtherApplications:)
                                      keyEquivalent:@"h"];
    hideOthers.keyEquivalentModifierMask = NSEventModifierFlagOption |
                                           NSEventModifierFlagCommand;
    [menu addItemWithTitle:@"Show All"
                    action:@selector(unhideAllApplications:)
             keyEquivalent:@""];
    [menu addItem:[NSMenuItem separatorItem]];
    NSMenuItem *quit = [menu
        addItemWithTitle:[@"Quit " stringByAppendingString:appName]
                  action:@selector(performWordQuit:)
           keyEquivalent:@"q"];
    quit.target = g_bridge;
    return menu;
}

void WBMacNativeMenuSet(struct WBWindow *owner, struct WBMenu *root) {
    int i, count;
    if (!WBUseNativeMenu()) return;
    if (g_bridge == nil) g_bridge = [WBMacMenuDelegate new];
    g_bridge.owner = owner;
    g_bridge.root = root;
    g_bridge.model = root;
    g_bridge.topIndex = -1;

    NSMenu *main = [[NSMenu alloc] initWithTitle:@"MainMenu"];
    NSMenuItem *appItem = [[NSMenuItem alloc] initWithTitle:@"Microsoft Word"
                                                       action:NULL
                                                keyEquivalent:@""];
    appItem.submenu = WBMacApplicationMenu();
    [main addItem:appItem];
    count = WBMenuNativeCount(root);
    for (i = 0; i < count; ++i) {
        unsigned flags = WBMenuNativeFlags(root, i);
        void *child = WBMenuNativeSubmenu(root, i);
        if (flags & MF_SEPARATOR) continue;
        NSString *title = WBMacMenuTitle(WBMenuNativeText(root, i));
        if (title.length == 0) continue;
        NSMenuItem *top = [[NSMenuItem alloc]
            initWithTitle:title
                   action:NULL keyEquivalent:@""];
        if (child != NULL) {
            top.submenu = WBMacBuildMenu(g_bridge, child, i);
        } else {
            /* Win16 permits a command directly on the menu bar (Word uses
             * this for Help). AppKit requires every main-menu item to own a
             * submenu, so give the command a conventional Help entry. */
            NSMenu *submenu = [[NSMenu alloc] initWithTitle:title];
            NSString *itemTitle =
                [title caseInsensitiveCompare:@"Help"] == NSOrderedSame
                    ? @"Microsoft Word Help"
                    : title;
            NSMenuItem *commandItem = [[NSMenuItem alloc]
                initWithTitle:itemTitle action:@selector(performWordCommand:)
                keyEquivalent:@""];
            commandItem.target = g_bridge;
            commandItem.tag = (NSInteger)WBMenuNativeCommand(root, i);
            [submenu addItem:commandItem];
            top.submenu = submenu;
        }
        [main addItem:top];
        if ([title caseInsensitiveCompare:@"Window"] == NSOrderedSame)
            [NSApp setWindowsMenu:top.submenu];
        if ([title caseInsensitiveCompare:@"Help"] == NSOrderedSame)
            [NSApp setHelpMenu:top.submenu];
    }
    g_word_main_menu = main;
    [NSApp setMainMenu:main];
}

void WBMacNativeMenuSync(void) {
    if (g_preparing || !WBUseNativeMenu() || g_bridge == nil ||
        g_bridge.root == NULL)
        return;
    /* Refresh the existing mirror in place. Replacing NSApp.mainMenu for
     * every EnableMenuItem/ChangeMenu call makes AppKit repeatedly migrate
     * its standard Dictation and Emoji entries into Edit, producing visible
     * duplicates. SetMenu still rebuilds when Word changes the root model. */
    for (NSMenuItem *top in g_word_main_menu.itemArray) {
        id delegate = top.submenu.delegate;
        if ([delegate isKindOfClass:[WBMacMenuDelegate class]])
            [(WBMacMenuDelegate *)delegate refresh:top.submenu];
    }
}

int WBMacNativeMenuSnapshot(char *json, size_t capacity) {
    if (json == NULL || capacity == 0 || !WBUseNativeMenu() ||
        NSApp.mainMenu == nil) {
        return 0;
    }
    NSMutableArray *menus = [NSMutableArray array];
    NSMutableArray *sourceMenus = [NSMutableArray array];
    for (int index = 0; index < WBMenuNativeCount(g_bridge.root); ++index) {
        [sourceMenus addObject:@{
            @"title" : WBMacMenuTitle(
                WBMenuNativeText(g_bridge.root, index)),
            @"items" : @(WBMenuNativeCount(
                WBMenuNativeSubmenu(g_bridge.root, index))),
            @"command" : @(WBMenuNativeCommand(g_bridge.root, index)),
        }];
    }
    for (NSMenuItem *top in NSApp.mainMenu.itemArray) {
        NSMutableArray *items = [NSMutableArray array];
        for (NSMenuItem *item in top.submenu.itemArray) {
            if (item.isSeparatorItem) {
                [items addObject:@{ @"separator" : @YES }];
                continue;
            }
            [items addObject:@{
                @"title" : item.title ?: @"",
                @"key" : item.keyEquivalent ?: @"",
                @"modifiers" : @(item.keyEquivalentModifierMask),
                @"enabled" : @(item.isEnabled),
                @"checked" : @(item.state == NSControlStateValueOn),
                @"command" : @(item.tag),
            }];
        }
        [menus addObject:@{ @"title" : top.title ?: @"", @"items" : items }];
    }
    NSDictionary *snapshot = @{
        @"ok" : @YES, @"menus" : menus, @"sourceMenus" : sourceMenus
    };
    NSError *error = nil;
    NSData *data = [NSJSONSerialization dataWithJSONObject:snapshot
                                                   options:0 error:&error];
    if (data == nil || error != nil || data.length + 1 > capacity) return 0;
    memcpy(json, data.bytes, data.length);
    json[data.length] = '\0';
    return 1;
}

int WBMacNativeMenuInvokePath(const char *path) {
    if (path == NULL || !WBUseNativeMenu() || NSApp.mainMenu == nil) return 0;
    NSString *request = [NSString stringWithUTF8String:path];
    NSRange slash = [request rangeOfString:@"/"];
    if (slash.location == NSNotFound) return 0;
    NSString *menuTitle = [request substringToIndex:slash.location];
    NSString *itemTitle = [request substringFromIndex:slash.location + 1];
    for (NSMenuItem *top in NSApp.mainMenu.itemArray) {
        if ([top.title caseInsensitiveCompare:menuTitle] != NSOrderedSame)
            continue;
        NSMenu *menu = top.submenu;
        if ([menu.delegate respondsToSelector:@selector(menuWillOpen:)])
            [menu.delegate menuWillOpen:menu];
        NSInteger index = [menu indexOfItemWithTitle:itemTitle];
        if (index < 0) {
            for (NSInteger candidate = 0;
                 candidate < menu.numberOfItems; ++candidate) {
                NSString *title = [menu itemAtIndex:candidate].title;
                if ([title rangeOfString:itemTitle
                                 options:(NSCaseInsensitiveSearch |
                                          NSAnchoredSearch)].location !=
                    NSNotFound) {
                    index = candidate;
                    break;
                }
            }
        }
        if (index < 0) return 0;
        NSMenuItem *item = [menu itemAtIndex:index];
        if (!item.isEnabled || item.action == NULL) return 0;
        [menu performActionForItemAtIndex:index];
        return 1;
    }
    return 0;
}
