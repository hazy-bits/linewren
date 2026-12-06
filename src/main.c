#include "mac-toolbox.h"
#include "editor.h"
#include "html-preview.h"
#include "settings.h"
#include "text-files.h"
#include "workspace.h"
#if TARGET_API_MAC_CARBON
#include "spelling.h"
#include <CarbonEvents.h>
#include <CFURL.h>
#include <Navigation.h>
#else
#include <InputSprocket.h>
#include <LowMem.h>
#include <StandardFile.h>
#endif

#include <Devices.h>
#include <AppleEvents.h>
#include <AERegistry.h>
#include <Appearance.h>
#include <ATSUnicode.h>
#include <TextServices.h>
#include <Dialogs.h>
#include <Drag.h>
#include <Events.h>
#include <Fonts.h>
#include <Icons.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Scrap.h>
#include <TextEdit.h>
#include <TextUtils.h>
#include <NumberFormatting.h>
#include <Sound.h>
#include <Windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef LINEWREN_SMOKE_TEST
#include "classic-test.h"
#endif

enum {
    kAppleMenu = 128,
    kFileMenu = 129,
    kEditMenu = 130,
    kViewMenu = 131,
    kFontMenu = 133,
    kSizeMenu = 134,
    kWindowMenu = 137,
    kRecentMenu = 138,
    kSpellingMenu = 139
};

enum { kFindItem = 12, kFindNextItem = 13, kFindPreviousItem = 14, kReplaceItem = 15 };
enum { kSpellingItem = kTaskItem + 2 };
enum { kReviewSpelling = 1, kCheckSpelling, kLiveSpelling };
static SearchField gFindText;
static SearchField gReplaceText;
enum { kFindRow = 24 };
static struct {
    WindowRef window;
    Boolean expanded, replaceField, selectAll;
    unsigned caret, count, ordinal;
} gFind;
static void CloseFind(void);
static void SpellingLanguageLabel(Editor *editor, Str255 label);
static Boolean ChooseSpellingLanguage(Editor *editor, WindowRef window, Point point);
static Rect FindBounds(WindowRef window);
static TSMDocumentID gTextInput;

enum {
    kAboutItem = 1,
    kNewItem = 1,
    kOpenItem = 2,
    kOpenRecentItem = 3,
    kQuickOpenItem = 4,
    kOpenFolderItem = 5,
    kCloseItem = 7,
    kSaveItem = 8,
    kSaveAsItem = 9,
    kOpenMacRomanItem = 11,
    kReloadItem = 12,
    kQuitItem = 14
};

#if TARGET_API_MAC_CARBON
enum { kMinimizeItem = 1, kZoomItem = 2 };
#else
enum { kZoomItem = 1 };
#endif
enum { kFirstDocumentItem = kZoomItem + 2 };
static MenuRef gWindowMenu, gRecentMenu;
static OSStatus ZoomDocument(WindowRef window, short part);
static Rect gNextWindowRect;
static Boolean gRunning = true;
static AppSettings gSettings;
typedef struct PreviewView {
    struct PreviewView *next;
    WindowRef owner, window;
    Editor *reader;
    HTMLPreview *html;
    unsigned splitRatio;
    unsigned long dividerClickAt;
    Point dividerClickPoint;
    Boolean dividerClicked;
    unsigned revision, documentVersion;
    Boolean checked, ready, hiddenForFocus;
    unsigned long checkedAt;
#if TARGET_API_MAC_CARBON
    CFStringRef title;
#else
    Str255 title;
#endif
} PreviewView;
static PreviewView *gPreviews;

static PreviewView *FindPreview(WindowRef window)
{
    for(PreviewView *preview = gPreviews; preview != NULL; preview = preview->next) {
        if(window == preview->owner || window == preview->window)
            return preview;
    }
    return NULL;
}

static Boolean IsPreviewWindow(WindowRef window)
{
    PreviewView *preview = FindPreview(window);
    return preview != NULL && window != preview->owner;
}

#if TARGET_API_MAC_CARBON
static RgnHandle gPaintRegion;
#endif

enum { kQuickResultLimit = 8, kQuickRowHeight = 18, kQuickFieldHeight = 28 };
enum { kPanelInset = 6, kPanelWidth = 360 };
static struct {
    Boolean visible, searching;
    WindowRef window;
    SearchField query;
    FSSpec files[kQuickResultLimit];
#if !TARGET_API_MAC_CARBON
    short filenameFonts[kQuickResultLimit];
#endif
    unsigned count;
    unsigned selected;
} gQuickOpen;
static void DismissQuickOpen(void);
static DragTrackingHandlerUPP gTrackDrop;
static DragReceiveHandlerUPP gReceiveDrop;
static struct {
    DragRef drag;
    WindowRef source;
    Rect caret;
} gTextDrag;

enum {
    kLightTheme = 1, kDarkTheme = 2, kSidebarItem = 4, kOutlineItem = 5,
    kSplitPreviewItem = 6, kFocusItem = 7, kWindowPreviewItem = 9, kHTMLPreviewItem = 10,
    kLineFocusItem = 12, kParagraphFocusItem = 13, kTypewriterItem = 15,
    kFirstCounterItem = 17, kMonospaceItem = 21
};
static Boolean gSidebarVisible = true;
static Boolean gFocusMode;

static const EditorTheme kThemes[] = {
    {
        .page = {0xf0f0, 0xf0f0, 0xf0f0},
        .text = {0x3838, 0x3838, 0x3838},
        .marker = {0x8585, 0x8585, 0x8585},
        .secondary = {0x6666, 0x6666, 0x6666},
        .caret = {0x2424, 0x6464, 0xc9c9},
        .panel = {0xe7e7, 0xe7e7, 0xe7e7},
        .divider = {0xcdcd, 0xcdcd, 0xcdcd}
    }, {
        .page = {0x1919, 0x1919, 0x1919},
        .text = {0xbdbd, 0xbdbd, 0xbdbd},
        .marker = {0x7474, 0x7474, 0x7474},
        .secondary = {0x8c8c, 0x8c8c, 0x8c8c},
        .caret = {0x6161, 0x9494, 0xe0e0},
        .panel = {0x2222, 0x2222, 0x2222},
        .divider = {0x3838, 0x3838, 0x3838}
    }
};
static short gTheme = kLightTheme;

static void UpdateThemeMenu(void)
{
    MenuRef menu = GetMenu(kViewMenu);
    CheckMenuItem(menu, kLightTheme, gTheme == kLightTheme);
    CheckMenuItem(menu, kDarkTheme, gTheme == kDarkTheme);
    CheckMenuItem(menu, kSidebarItem, gSidebarVisible);
    CheckMenuItem(menu, kFocusItem, gFocusMode);
    CheckMenuItem(menu, kTypewriterItem, gSettings.typewriter);
    CheckMenuItem(menu, kLineFocusItem, gSettings.focusMode == kEditorFocusLine);
    CheckMenuItem(menu, kParagraphFocusItem, gSettings.focusMode == kEditorFocusParagraph);
    CheckMenuItem(menu, kOutlineItem, gSettings.outlineVisible);
    CheckMenuItem(menu, kMonospaceItem, gSettings.monospace);
    for(short i = kCounterWords; i <= kCounterHidden; ++i)
        CheckMenuItem(menu, kFirstCounterItem + i, gSettings.counter == i);
}

enum { kLargerItem = 1, kSmallerItem = 2, kFirstSizeItem = 4 };
static const short kSizes[] = {10, 12, 13, 14, 16, 18, 20, 24};
static EditorTypography gTypography;
static MenuRef gFontMenu, gSizeMenu;
static short gFontItem;

static EditorTypography SourceTypography(void)
{
    EditorTypography typography = gTypography;
    if(gSettings.monospace)
        typography.monospace = EditorMonospaceFamily(&typography.family);
    if(!typography.monospace)
        typography.family = gTypography.family;
    return typography;
}

static short FindFontItem(ConstStr255Param name)
{
    Str255 label;
    for(short item = 1; item <= CountMenuItems(gFontMenu); ++item) {
        GetMenuItemText(gFontMenu, item, label);
        if(EqualString(name, label, false, true))
            return item;
    }
    return 0;
}

static short SizeItem(short points)
{
    for(unsigned i = 0; i < sizeof(kSizes) / sizeof(*kSizes); ++i) {
        if(kSizes[i] == points)
            return kFirstSizeItem + i;
    }
    return 0;
}

static void UpdateTypographyMenus(void)
{
    short selected = gFontItem;
    if(gSettings.monospace) {
        Str255 name;
        GetFontName(SourceTypography().family, name);
        selected = FindFontItem(name);
    }
    for(short item = 1, count = CountMenuItems(gFontMenu); item <= count; ++item)
        CheckMenuItem(gFontMenu, item, item == selected);
    short size = SizeItem(gTypography.points);
    short last = CountMenuItems(gSizeMenu);
    for(short item = kFirstSizeItem; item <= last; ++item)
        CheckMenuItem(gSizeMenu, item, item == size);
    if(size < last)
        EnableMenuItem(gSizeMenu, kLargerItem);
    else
        DisableMenuItem(gSizeMenu, kLargerItem);
    if(size > kFirstSizeItem)
        EnableMenuItem(gSizeMenu, kSmallerItem);
    else
        DisableMenuItem(gSizeMenu, kSmallerItem);
}

static short FeatureFont(ConstStr255Param name, short featured)
{
    short item = FindFontItem(name);
    if(item == 0)
        return featured;
    DeleteMenuItem(gFontMenu, item);
    InsertMenuItem(gFontMenu, "\pX", featured);
    SetMenuItemText(gFontMenu, ++featured, name);
    return featured;
}

static Boolean InitTypographyMenus(void)
{
    gTypography = EditorDefaultTypography();
    gFontMenu = NewMenu(kFontMenu, "\pFont");
    gSizeMenu = NewMenu(kSizeMenu, "\pSize");
    if(gFontMenu == NULL || gSizeMenu == NULL)
        return false;

    AppendResMenu(gFontMenu, 'FOND');
    static const ConstStr255Param favorites[] = {
        "\pVerdana", "\pGeneva", "\pChicago", "\pCharcoal", "\pArial", "\pHelvetica",
        "\pGeorgia", "\pNew York", "\pTimes", "\pMonaco", "\pCourier"
    };
    short featured = 0;
    for(unsigned i = 0; i < sizeof(favorites) / sizeof(*favorites); ++i)
        featured = FeatureFont(favorites[i], featured);
    if(featured != 0 && featured < CountMenuItems(gFontMenu))
        InsertMenuItem(gFontMenu, "\p-", featured);

    Str255 name;
    GetFontName(gTypography.family, name);
    gFontItem = FindFontItem(name);
    if(gFontItem == 0 && name[0] != 0) {
        InsertMenuItem(gFontMenu, "\pX", 0);
        SetMenuItemText(gFontMenu, 1, name);
        gFontItem = 1;
    }
    AppendMenu(gSizeMenu, "\pLarger/+;Smaller/-;-");
    for(unsigned i = 0; i < sizeof(kSizes) / sizeof(*kSizes); ++i) {
        Str255 label;
        NumToString(kSizes[i], label);
        AppendMenu(gSizeMenu, label);
    }
    UpdateTypographyMenus();
    InsertMenu(gFontMenu, 0);
    InsertMenu(gSizeMenu, 0);
    DrawMenuBar();
    return true;
}

static Editor *GetDocument(WindowRef window)
{
    if(window == NULL || GetWindowKind(window) < 0)
        return NULL;
    return (Editor *)GetWRefCon(window);
}

static WindowRef FirstWindow(void)
{
#if TARGET_API_MAC_CARBON
    return GetWindowList();
#else
    return FrontWindow();
#endif
}

static Boolean InitDocumentMenus(void)
{
    gWindowMenu = GetMenu(kWindowMenu);
    gRecentMenu = NewMenu(kRecentMenu, "\pOpen Recent");
    MenuRef spelling = GetMenu(kSpellingMenu);
    if(gWindowMenu == NULL || gRecentMenu == NULL || spelling == NULL)
        return false;
#if TARGET_API_MAC_CARBON
    InsertMenuItem(gWindowMenu, "\pMinimize/M", 0);
#endif
    InsertMenu(gWindowMenu, 0);
    InsertMenu(gRecentMenu, hierMenu);
    InsertMenu(spelling, hierMenu);
    if(SetMenuItemHierarchicalID(GetMenuHandle(kEditMenu), kSpellingItem, kSpellingMenu) != noErr)
        return false;
    SetMenuItemHierarchicalID(GetMenu(kFileMenu), kOpenRecentItem, kRecentMenu);
    SetMenuItemModifiers(GetMenu(kFileMenu), kSaveAsItem, kMenuShiftModifier);
    SetMenuItemModifiers(GetMenu(kEditMenu), kRedoItem, kMenuShiftModifier);
    SetMenuItemModifiers(GetMenu(kEditMenu), kFindPreviousItem, kMenuShiftModifier);
    return true;
}

static void AppendMenuLabel(MenuRef menu, ConstStr255Param label)
{
    AppendMenu(menu, "\pX");
    SetMenuItemText(menu, CountMenuItems(menu), label);
}

static void AppendFilenameLabel(MenuRef menu, ConstStr255Param label, const FSSpec *file)
{
    AppendMenuLabel(menu, label);
#if !TARGET_API_MAC_CARBON
    short font = WorkspaceFilenameFont(file);
    if(font > 0)
        SetMenuItemFontID(menu, CountMenuItems(menu), font);
#else
    (void)file;
#endif
}

static void RefreshDocumentMenus(void)
{
    while(CountMenuItems(gRecentMenu) > 0)
        DeleteMenuItem(gRecentMenu, CountMenuItems(gRecentMenu));
    for(unsigned i = 0; i < gSettings.recentCount; ++i)
        AppendFilenameLabel(gRecentMenu, gSettings.recent[i].name, &gSettings.recent[i]);
    if(gSettings.recentCount > 0)
        AppendMenu(gRecentMenu, "\p-;Clear Menu");

    while(CountMenuItems(gWindowMenu) >= kFirstDocumentItem)
        DeleteMenuItem(gWindowMenu, CountMenuItems(gWindowMenu));
    for(WindowRef window = FirstWindow(); window != NULL; window = GetNextWindow(window)) {
        Editor *editor = GetDocument(window);
        if(editor != NULL || (!gFocusMode && IsPreviewWindow(window))) {
#if TARGET_API_MAC_CARBON
            CFStringRef unicodeTitle;
            if(CopyWindowTitleAsCFString(window, &unicodeTitle) == noErr) {
                AppendMenu(gWindowMenu, "\pX");
                SetMenuItemTextWithCFString(gWindowMenu, CountMenuItems(gWindowMenu), unicodeTitle);
                CFRelease(unicodeTitle);
            } else
#endif
            {
                Str255 title;
                GetWTitle(window, title);
                if(editor != NULL)
                    AppendFilenameLabel(gWindowMenu, title,
                        WorkspaceCurrentFile(EditorWorkspace(editor)));
                else
                    AppendMenuLabel(gWindowMenu, title);
            }
            CheckMenuItem(gWindowMenu, CountMenuItems(gWindowMenu), window == FrontWindow());
        }
    }
}

static void SelectDocument(WindowRef window)
{
    if(IsWindowCollapsed(window))
        CollapseWindow(window, false);
    SelectWindow(window);
}

enum { kOutlineWidth = 148, kOutlineFirstRow = 4, kOutlineRowHeight = 16, kOutlinePager = 22 };
enum { kSplitScale = 1000, kMinimumSplitPane = 140 };

static Boolean SplitPreview(WindowRef window)
{
    PreviewView *preview = FindPreview(window);
    return !gFocusMode && preview != NULL && preview->owner == window && preview->window == window;
}

static Boolean SidebarShown(WindowRef window)
{
    return gSidebarVisible && !gFocusMode &&
           (!SplitPreview(window) || WindowCanvas(window).right >= kSidebarWidth + 400);
}

static Rect DocumentBounds(WindowRef window)
{
    Rect bounds = WindowCanvas(window);
    if(SidebarShown(window))
        bounds.left += kSidebarWidth;
    if(!gFocusMode)
        bounds.bottom -= 23;
    bounds.left += 22;
    bounds.right -= 2;
    bounds.top += 17;
    bounds.bottom -= 17;
    return bounds;
}

static Rect PreviewSplitArea(WindowRef window)
{
    Rect area = WindowCanvas(window);
    if(SidebarShown(window))
        area.left += kSidebarWidth + 1;
    return area;
}

static short ClampPreviewDivider(Rect area, short divider)
{
    short minimum = (area.right - area.left) / 2;
    if(minimum > kMinimumSplitPane)
        minimum = kMinimumSplitPane;
    if(divider < area.left + minimum)
        return area.left + minimum;
    if(divider > area.right - minimum)
        return area.right - minimum;
    return divider;
}

static short PreviewDivider(WindowRef window)
{
    Rect area = PreviewSplitArea(window);
    PreviewView *preview = FindPreview(window);
    unsigned ratio = preview != NULL ? preview->splitRatio : kSplitScale / 2;
    short width = ((long)(area.right - area.left) * ratio + kSplitScale / 2) / kSplitScale;
    return ClampPreviewDivider(area, area.left + width);
}

static Rect PreviewDividerHitBounds(WindowRef window)
{
    Rect view = DocumentBounds(window);
    short divider = PreviewDivider(window);
    return (Rect){view.top - 6, divider - 2, view.bottom, divider + 5};
}

static Rect EditorBounds(WindowRef window)
{
    Rect view = DocumentBounds(window);
    if(SplitPreview(window))
        view.right = PreviewDivider(window) - 2;
    return view;
}

static Rect PreviewBounds(WindowRef window, Boolean split)
{
    Rect view = split ? DocumentBounds(window) : WindowCanvas(window);
    if(split)
        view.left = PreviewDivider(window) + 22;
    else {
        view.left += 20;
        view.right -= 2;
        view.top += 15;
        view.bottom -= 17;
    }
    return view;
}

static Rect OutlineBounds(Rect view)
{
    view.right -= kEditorScrollbarWidth;
    short width = view.right - view.left - 180;
    if(!gSettings.outlineVisible || gFocusMode || width < 94 ||
       view.bottom - view.top < kOutlineFirstRow + kOutlineRowHeight + kOutlinePager)
        return (Rect){0};
    view.left = view.right - (width < kOutlineWidth ? width : kOutlineWidth);
    return view;
}

static void LayoutEditor(WindowRef window)
{
    Rect view = EditorBounds(window);
    Rect outline = OutlineBounds(view);
    EditorResize(GetDocument(window), &view, &outline);
    if(SplitPreview(window)) {
        Rect bounds = PreviewBounds(window, true);
        EditorResize(FindPreview(window)->reader, &bounds, NULL);
    }
}

static void SetPreviewSplitRatio(WindowRef window, unsigned ratio)
{
    PreviewView *preview = FindPreview(window);
    if(preview->splitRatio == ratio)
        return;
    preview->splitRatio = ratio;
    SetWindowProperty(window, 'Lnwr', 'splt', sizeof(ratio), &ratio);
    LayoutEditor(window);
    Rect area = PreviewSplitArea(window);
    area.bottom -= 23;
    InvalidateRect(&area);
}

static void ResizePreviewDivider(WindowRef window, short divider)
{
    Rect area = PreviewSplitArea(window);
    short width = area.right - area.left;
    divider = ClampPreviewDivider(area, divider);
    if(width <= 0 || divider == PreviewDivider(window))
        return;
    SetPreviewSplitRatio(window, ((long)(divider - area.left) * kSplitScale + width / 2) / width);
}

static void ClickPreviewDivider(WindowRef window, Point point, unsigned long when)
{
    PreviewView *preview = FindPreview(window);
    if(preview->dividerClicked && when - preview->dividerClickAt <= GetDblTime() &&
       abs(point.h - preview->dividerClickPoint.h) <= 4 &&
       abs(point.v - preview->dividerClickPoint.v) <= 4) {
        preview->dividerClicked = false;
        SetPreviewSplitRatio(window, kSplitScale / 2);
    } else {
        preview->dividerClicked = true;
        preview->dividerClickAt = when;
        preview->dividerClickPoint = point;
    }
}

static void TrackPreviewDivider(WindowRef window, Point point, unsigned long when)
{
    RgnHandle region = NewRgn();
    if(region == NULL)
        return;
    short divider = PreviewDivider(window), grab = point.h - divider;
    Rect guide = PreviewDividerHitBounds(window);
    guide.left = divider;
    guide.right = divider + 1;
    RectRgn(region, &guide);
    Rect area = PreviewSplitArea(window);
    Rect limits = {guide.top, ClampPreviewDivider(area, area.left) + grab,
                   guide.bottom, ClampPreviewDivider(area, area.right) + grab + 1};
    Rect slop = WindowCanvas(window);
    InsetRect(&slop, -16, -16);
    unsigned long delta = DragGrayRgn(region, point, &limits, &slop, hAxisOnly, NULL);
    DisposeRgn(region);
    if(delta == 0) {
        ClickPreviewDivider(window, point, when);
    } else {
        FindPreview(window)->dividerClicked = false;
        if(delta != 0x80008000UL)
            ResizePreviewDivider(window, divider + (short)delta);
    }
}

static void UpdatePreviewTitle(PreviewView *preview)
{
    if(preview->window == preview->owner)
        return;
#if TARGET_API_MAC_CARBON
    CFStringRef title;
    if(CopyWindowTitleAsCFString(preview->owner, &title) != noErr)
        return;
    if(preview->title == NULL || !CFEqual(title, preview->title)) {
        CFStringRef format = preview->html != NULL ? CFSTR("HTML Preview: %@") : CFSTR("Preview: %@");
        CFStringRef label = CFStringCreateWithFormat(NULL, NULL, format, title);
        if(label != NULL) {
            SetWindowTitleWithCFString(preview->window, label);
            CFRelease(label);
            if(preview->title != NULL)
                CFRelease(preview->title);
            preview->title = CFRetain(title);
        }
    }
    CFRelease(title);
#else
    Str255 title, label;
    ConstStr255Param prefix = preview->html != NULL ? "\pHTML Preview: " : "\pPreview: ";
    memcpy(label, prefix, prefix[0] + 1);
    GetWTitle(preview->owner, title);
    if(!EqualString(title, preview->title, true, true)) {
        memcpy(preview->title, title, title[0] + 1);
        unsigned length = title[0] < 255 - label[0] ? title[0] : 255 - label[0];
        memcpy(label + label[0] + 1, title + 1, length);
        label[0] += length;
        SetWTitle(preview->window, label);
    }
#endif
}

static void RefreshPreview(PreviewView *preview)
{
    unsigned long now = TickCount();
    if(preview->checked && now - preview->checkedAt < 12)
        return;
    preview->checkedAt = now;
    UpdatePreviewTitle(preview);
    Editor *source = GetDocument(preview->owner);
    unsigned revision = EditorRevision(source), document = EditorDocumentVersion(source);
    if(preview->checked && preview->revision == revision)
        return;
    SetPortWindowPort(preview->window);
    Boolean wasReady = preview->ready;
    Boolean split = preview->window == preview->owner;
    preview->ready = EditorIsMarkdown(source) &&
        (preview->html != NULL
            ? HTMLPreviewLoad(preview->html, source, &kThemes[gTheme - 1])
            : EditorRenderPreview(preview->reader, source,
                wasReady && document == preview->documentVersion));
    if(!preview->ready && (wasReady || !preview->checked || document != preview->documentVersion)) {
        Rect bounds = PreviewBounds(preview->window, split);
        InvalidateRect(&bounds);
    }
    preview->revision = revision;
    preview->documentVersion = document;
    preview->checked = true;
}

static void UpdatePreviewVisibility(void)
{
    for(PreviewView *preview = gPreviews; preview != NULL; preview = preview->next) {
        if(gFocusMode && preview->owner == preview->window) {
            SetPortWindowPort(preview->window);
            EditorHidePreview(preview->reader);
        } else if(gFocusMode) {
            preview->hiddenForFocus = IsWindowVisible(preview->window);
            if(preview->hiddenForFocus) {
                if(preview->html != NULL) {
                    SetPortWindowPort(preview->window);
                    HTMLPreviewActivate(preview->html, false);
                }
                HideWindow(preview->window);
            }
        } else {
            if(preview->hiddenForFocus)
                ShowWindow(preview->window);
            preview->hiddenForFocus = false;
            preview->checkedAt = TickCount() - 12;
            RefreshPreview(preview);
        }
    }
}

static WindowRef NewPreviewWindow(WindowRef owner)
{
    Rect screen = MainScreenBounds(), canvas = WindowCanvas(owner);
    short screenWidth = screen.right - screen.left;
    short width = screenWidth / 2 - 16;
    if(width > 560)
        width = 560;
    short left = screen.right - width - 12;
    short height = canvas.bottom;
    if(height > screen.bottom - screen.top - GetMBarHeight() - 52)
        height = screen.bottom - screen.top - GetMBarHeight() - 52;
    short top = screen.top + GetMBarHeight() + 36;
    Rect bounds = {top, left, top + height, left + width};
    WindowRef window;
#if TARGET_API_MAC_CARBON
    if(CreateNewWindow(kDocumentWindowClass, kWindowStandardDocumentAttributes,
                       &bounds, &window) != noErr)
        return NULL;
    SetWTitle(window, "\pMarkdown Preview");
#else
    window = NewCWindow(NULL, &bounds, "\pMarkdown Preview", false, zoomDocProc,
                        (WindowPtr)-1, true, 0);
#endif
    if(window != NULL)
        SetWRefCon(window, 0);
    return window;
}

static void DisposePreview(PreviewView *preview)
{
    PreviewView **link = &gPreviews;
    while(*link != preview)
        link = &(*link)->next;
    *link = preview->next;
    SetPortWindowPort(preview->window);
    if(preview->html != NULL)
        HTMLPreviewDelete(preview->html);
    else
        EditorDelete(preview->reader);
    if(preview->window != preview->owner)
        DisposeWindow(preview->window);
    SetPortWindowPort(preview->owner);
#if TARGET_API_MAC_CARBON
    if(preview->title != NULL)
        CFRelease(preview->title);
#endif
    free(preview);
}

static void TogglePreview(WindowRef window, short mode)
{
    if(gFocusMode)
        return;
    PreviewView *old = FindPreview(window);
    WindowRef owner = old != NULL ? old->owner : window;
    Boolean split = mode == kSplitPreviewItem, html = mode == kHTMLPreviewItem;
    Boolean wasSplit = old != NULL && old->window == owner;
    if(old != NULL && wasSplit == split && (old->html != NULL) == html) {
        DisposePreview(old);
        SetPortWindowPort(owner);
        LayoutEditor(owner);
        InvalidateWindow(owner);
        return;
    }
    Editor *source = GetDocument(owner);
    if(source == NULL || !EditorIsMarkdown(source))
        return;
    PreviewView *preview = calloc(1, sizeof(*preview));
    if(preview == NULL) {
        SysBeep(1);
        return;
    }
    preview->owner = owner;
    if(GetWindowProperty(owner, 'Lnwr', 'splt', sizeof(preview->splitRatio),
                         NULL, &preview->splitRatio) != noErr)
        preview->splitRatio = kSplitScale / 2;
    preview->window = split ? owner : NewPreviewWindow(owner);
    if(preview->window != NULL) {
        SetPortWindowPort(preview->window);
        Rect bounds = PreviewBounds(preview->window, split);
        if(html)
            preview->html = HTMLPreviewNew(preview->window, &bounds);
        else
            preview->reader = EditorNewPreview(preview->window, &bounds);
    }
    if(preview->reader == NULL && preview->html == NULL) {
        if(!split && preview->window != NULL)
            DisposeWindow(preview->window);
        free(preview);
        SetPortWindowPort(owner);
        SysBeep(1);
        return;
    }
    if(old != NULL)
        DisposePreview(old);
    preview->next = gPreviews;
    gPreviews = preview;
    SetPortWindowPort(preview->window);
    if(preview->reader != NULL) {
        EditorSetTheme(preview->reader, &kThemes[gTheme - 1]);
        EditorSetTypography(preview->reader, gTypography);
    }
    SetPortWindowPort(owner);
    LayoutEditor(owner);
    InvalidateWindow(owner);
    RefreshPreview(preview);
    if(!split) {
        ShowWindow(preview->window);
        SelectDocument(preview->window);
    } else {
        SelectDocument(owner);
    }
}

static void InvalidateFooter(WindowRef window)
{
    if(gFocusMode)
        return;
    Rect footer = WindowCanvas(window);
    footer.top = footer.bottom - 23;
    InvalidateRect(&footer);
}

static void ApplyViewLayout(void)
{
    GrafPtr port;
    GetPort(&port);
    for(WindowRef window = FrontWindow(); window != NULL; window = GetNextWindow(window)) {
        Editor *editor = GetDocument(window);
        if(editor != NULL) {
            SetPortWindowPort(window);
            LayoutEditor(window);
            WorkspaceRefreshSidebar(EditorWorkspace(editor), window);
            InvalidateWindow(window);
        }
    }
    SetPort(port);
    UpdateThemeMenu();
}

#if !TARGET_API_MAC_CARBON
static Handle gDocumentWDEF;
static Handle gTitleWDEF;

static pascal long DocumentWDEF(short variant, WindowRef window, short message, long parameter)
{
    Editor *editor = GetDocument(window);
    short font = editor != NULL ? WorkspaceTitleFont(EditorWorkspace(editor)) : 0;
    short original = 0;
    /* The Classic window definition takes its title font from the system font. */
    if(font > 0) {
        original = LMGetSysFontFam();
        LMSetSysFontFam(font);
    }
    long result = InvokeWindowDefUPP(variant, window, message, parameter,
                                    (WindowDefUPP)*gDocumentWDEF);
    if(font > 0)
        LMSetSysFontFam(original);
    return result;
}

static void InstallDocumentWDEF(WindowRef window)
{
    WindowPeek record = (WindowPeek)window;
    if(gTitleWDEF == NULL) {
        static const RoutineDescriptor descriptor =
            BUILD_ROUTINE_DESCRIPTOR(uppWindowDefProcInfo, DocumentWDEF);
        if(PtrToHand(&descriptor, &gTitleWDEF, sizeof(descriptor)) == noErr)
            HLock(gTitleWDEF);
    }
    if(gTitleWDEF != NULL) {
        if(gDocumentWDEF == NULL)
            gDocumentWDEF = record->windowDefProc;
        record->windowDefProc = gTitleWDEF;
    }
}
#endif

static WindowRef NewDocument(OSStatus *outStatus)
{
    WindowRef window;
    Editor *editor;
    Rect view;
    OSStatus status;
    Str255 title = "\pUntitled";

    Rect screen = MainScreenBounds();
    if(gNextWindowRect.right > screen.right - 8 || gNextWindowRect.bottom > screen.bottom - 8)
        SetRect(&gNextWindowRect, 48, 64, 560, 400);

#if TARGET_API_MAC_CARBON
    status = CreateNewWindow(kDocumentWindowClass, kWindowStandardDocumentAttributes,
                             &gNextWindowRect, &window);
    if(status != noErr) {
        if(outStatus != NULL)
            *outStatus = status;
        return NULL;
    }
    SetWTitle(window, title);
#else
    window = NewCWindow(NULL, &gNextWindowRect, title, false,
                        zoomDocProc, (WindowPtr)-1, true, 0);
    if(window == NULL) {
        if(outStatus != NULL)
            *outStatus = memFullErr;
        return NULL;
    }
#endif

    SetPortWindowPort(window);
    view = EditorBounds(window);
    editor = EditorNew(window, &view, &status);
    if(outStatus != NULL)
        *outStatus = status;
    if(editor == NULL) {
        DisposeWindow(window);
        return NULL;
    }

    SetWRefCon(window, (long)editor);
#if !TARGET_API_MAC_CARBON
    InstallDocumentWDEF(window);
#endif
    EditorSetTheme(editor, &kThemes[gTheme - 1]);
    WorkspaceRestoreFolders(EditorWorkspace(editor), window,
                            gSettings.roots, gSettings.rootCount);
    EditorSetTypography(editor, SourceTypography());
    EditorSetTypewriter(editor, gSettings.typewriter);
    EditorSetFocusMode(editor, gSettings.focusMode);
    EditorSetLiveSpelling(editor, gSettings.liveSpelling);
    Rect outline = OutlineBounds(view);
    if(!EmptyRect(&outline))
        EditorResize(editor, &view, &outline);
    status = memFullErr;
    if(gTrackDrop != NULL && gReceiveDrop != NULL) {
        status = InstallTrackingHandler(gTrackDrop, window, NULL);
        if(status == noErr) {
            status = InstallReceiveHandler(gReceiveDrop, window, NULL);
            if(status != noErr)
                RemoveTrackingHandler(gTrackDrop, window);
        }
    }
    if(outStatus != NULL)
        *outStatus = status;
    ShowWindow(window);
    EditorActivate(editor, true);

    OffsetRect(&gNextWindowRect, 18, 18);
    return window;
}

static void ApplySettings(void)
{
    gTheme = gSettings.theme == kDarkTheme ? kDarkTheme : kLightTheme;
    gSidebarVisible = gSettings.sidebarVisible;
    gNextWindowRect = gSettings.window;
    if(gNextWindowRect.right - gNextWindowRect.left < 400 ||
       gNextWindowRect.bottom - gNextWindowRect.top < 260)
        SetRect(&gNextWindowRect, 48, 64, 560, 400);

    short family, savedFont = FindFontItem(gSettings.font);
    GetFNum(gSettings.font, &family);
    if(savedFont != 0 && EditorFontAvailable(family)) {
        gTypography.family = family;
        gFontItem = savedFont;
    } else {
        Str255 name;
        GetFontName(gTypography.family, name);
        gFontItem = FindFontItem(name);
    }
    if(SizeItem(gSettings.points) != 0)
        gTypography.points = gSettings.points;
    if(gSettings.lineSpacing >= -8 && gSettings.lineSpacing <= 8)
        gTypography.lineSpacing = gSettings.lineSpacing;
    short monoFamily;
    if(!EditorMonospaceFamily(&monoFamily))
        gSettings.monospace = false;
    UpdateTypographyMenus();
    UpdateThemeMenu();
}

static void CaptureWindowSettings(WindowRef window)
{
    Editor *editor = GetDocument(window);
    if(editor == NULL)
        return;
    Point origin = {0, 0};
    SetPortWindowPort(window);
    LocalToGlobal(&origin);
    SetRect(&gSettings.window, origin.h, origin.v,
            origin.h + WindowCanvas(window).right, origin.v + WindowCanvas(window).bottom);
    gSettings.rootCount = WorkspaceCopyFolders(EditorWorkspace(editor), gSettings.roots,
                                                kSettingsRootLimit);
}

static void SaveSettings(void)
{
    gSettings.theme = gTheme;
    gSettings.sidebarVisible = gSidebarVisible;
    gSettings.points = gTypography.points;
    gSettings.lineSpacing = gTypography.lineSpacing;
    Str255 font;
    GetFontName(gTypography.family, font);
    gSettings.font[0] = font[0] < sizeof(gSettings.font) ? font[0] : 0;
    memcpy(gSettings.font + 1, font + 1, gSettings.font[0]);
    CaptureWindowSettings(FrontWindow());
    SettingsSave(&gSettings);
}

static void CloseDocument(WindowRef window)
{
    Editor *editor;

    if(window == NULL)
        return;
    PreviewView *preview = FindPreview(window);
    if(preview != NULL) {
        Boolean detached = window != preview->owner;
        DisposePreview(preview);
        if(detached)
            return;
    }
    editor = GetDocument(window);
    if(editor != NULL) {
        if(gTrackDrop != NULL)
            RemoveTrackingHandler(gTrackDrop, window);
        if(gReceiveDrop != NULL)
            RemoveReceiveHandler(gReceiveDrop, window);
        if(gQuickOpen.visible && gQuickOpen.window == window)
            DismissQuickOpen();
        if(gFind.window == window)
            CloseFind();
        CaptureWindowSettings(window);
        SetPortWindowPort(window);
        WorkspaceFinishDocument(EditorWorkspace(editor));
#if !TARGET_API_MAC_CARBON
        if(gTitleWDEF != NULL)
            ((WindowPeek)window)->windowDefProc = gDocumentWDEF;
#endif
        EditorDelete(editor);
    }
    DisposeWindow(window);
}

static Boolean CanClose(WindowRef window)
{
    Editor *editor = GetDocument(window);
    if(editor != NULL) {
        SelectWindow(window);
        return WorkspaceCanClose(editor, window);
    }
    return true;
}

static void RememberDocument(Editor *editor)
{
    const FSSpec *file = WorkspaceCurrentFile(EditorWorkspace(editor));
    if(file != NULL)
        SettingsRememberFile(&gSettings, file);
}

static OSErr OpenDocumentWithEncoding(WindowRef source, const FSSpec *file, Boolean macRoman)
{
    CloseFind();
    for(WindowRef window = FirstWindow(); window != NULL; window = GetNextWindow(window)) {
        Editor *editor = GetDocument(window);
        if(editor != NULL && WorkspaceHasFile(EditorWorkspace(editor), file)) {
            SelectDocument(window);
            RememberDocument(editor);
            return noErr;
        }
    }
    WindowRef previous = FrontWindow();
    Boolean newWindow = source == NULL;
    if(newWindow)
        source = NewDocument(NULL);
    Editor *editor = GetDocument(source);
    if(editor == NULL)
        return memFullErr;
    OSErr error = macRoman ? WorkspaceOpenMacRoman(editor, source, file) :
                             WorkspaceOpen(editor, source, file);
    if(error == noErr) {
        RememberDocument(editor);
    } else {
        if(newWindow && GetDocument(previous) != NULL) {
            CloseDocument(source);
            source = previous;
            editor = GetDocument(source);
        }
        if(error != userCanceledErr)
            WorkspaceOpenError(EditorWorkspace(editor), source, error);
    }
    return error;
}

static OSErr OpenDocument(WindowRef source, const FSSpec *file)
{
    return OpenDocumentWithEncoding(source, file, false);
}

static void ChooseDocument(WindowRef window, Boolean macRoman)
{
    FSSpec file;
#if TARGET_API_MAC_CARBON
    NavDialogOptions options;
    NavReplyRecord reply = {0};
    OSErr error = NavGetDefaultDialogOptions(&options);
    if(error == noErr) {
        options.dialogOptionFlags &= ~kNavAllowMultipleFiles;
        error = NavGetFile(NULL, &reply, &options, NULL, NULL, NULL, NULL, NULL);
    }
    if(!reply.validRecord)
        return;
    AEKeyword keyword;
    DescType type;
    Size length;
    if(error == noErr)
        error = AEGetNthPtr(&reply.selection, 1, typeFSS, &keyword, &type,
                           &file, sizeof(file), &length);
    NavDisposeReply(&reply);
    if(error != noErr)
        return;
#else
    StandardFileReply reply;
    StandardGetFile(NULL, 0, NULL, &reply);
    if(!reply.sfGood)
        return;
    file = reply.sfFile;
#endif
    OpenDocumentWithEncoding(GetDocument(window) != NULL ? window : NULL, &file, macRoman);
}

static Rect QuickOpenBounds(WindowRef window)
{
    Rect view = DocumentBounds(window), bounds;
    Rect outline = OutlineBounds(view);
    if(!EmptyRect(&outline))
        view.right = outline.left;
    short width = view.right - view.left - 2 * kPanelInset;
    if(width > kPanelWidth)
        width = kPanelWidth;
    bounds.left = view.left + (view.right - view.left - width) / 2;
    bounds.right = bounds.left + width;
    bounds.top = view.top + kPanelInset;
    bounds.bottom = bounds.top + kQuickFieldHeight +
                    (gQuickOpen.count == 0 ? kQuickRowHeight :
                                             gQuickOpen.count * kQuickRowHeight) + 6;
    return bounds;
}

enum { kDropFile = 1, kDropFolder = 2, kDropText = 4, kDropFileURL = 'furl' };

static Boolean HasDropFlavor(DragRef drag, DragItemRef item, FlavorType flavor)
{
    FlavorFlags flags;
    return GetFlavorFlags(drag, item, flavor, &flags) == noErr && !(flags & flavorSenderOnly);
}

static Handle ReadDropData(DragRef drag, DragItemRef item, FlavorType flavor, Size limit)
{
    Size size;
    if(GetFlavorDataSize(drag, item, flavor, &size) != noErr || size <= 0 || size > limit)
        return NULL;
    Handle data = NewHandle(size);
    if(data == NULL)
        return NULL;
    Size read = size;
    HLock(data);
    OSErr error = GetFlavorData(drag, item, flavor, *data, &read, 0);
    HUnlock(data);
    if(error == noErr && read == size)
        return data;
    DisposeHandle(data);
    return NULL;
}

static OSErr ReadDropFile(DragRef drag, DragItemRef item, FSSpec *file)
{
    HFSFlavor hfs;
    Size size = sizeof(hfs);
    if(GetFlavorData(drag, item, kDragFlavorTypeHFS, &hfs, &size, 0) == noErr &&
       size == sizeof(hfs) && hfs.fileSpec.name[0] < sizeof(hfs.fileSpec.name)) {
        *file = hfs.fileSpec;
        return noErr;
    }
#if TARGET_API_MAC_CARBON
    Handle data = ReadDropData(drag, item, kDropFileURL, kDocumentTextLimit);
    if(data != NULL) {
        HLock(data);
        CFURLRef url = CFURLCreateWithBytes(NULL, (const UInt8 *)*data, GetHandleSize(data),
                                           kCFStringEncodingUTF8, NULL);
        DisposeHandle(data);
        if(url != NULL) {
            FSRef ref;
            Boolean found = CFURLGetFSRef(url, &ref);
            CFRelease(url);
            if(found)
                return FSGetCatalogInfo(&ref, kFSCatInfoNone, NULL, NULL, file, NULL);
        }
    }
#endif
    return dragNotAcceptedErr;
}

static unsigned DropItemKind(DragRef drag, DragItemRef item, FSSpec *file, long *directory,
                             FlavorType *textFlavor)
{
    if(HasDropFlavor(drag, item, kDragFlavorTypeHFS) ||
       HasDropFlavor(drag, item, kDropFileURL)) {
        if(ReadDropFile(drag, item, file) == noErr &&
           WorkspaceLocateFolder(file, directory) == noErr)
            return *directory == 0 ? kDropFile : kDropFolder;
        return 0;
    }
    if(HasDropFlavor(drag, item, kDragFlavorTypePromiseHFS))
        return 0;
    const FlavorType textFlavors[] = {'utxt', 'utf8', 'TEXT'};
    for(unsigned i = 0; i < sizeof(textFlavors) / sizeof(textFlavors[0]); ++i) {
        if(HasDropFlavor(drag, item, textFlavors[i])) {
            *textFlavor = textFlavors[i];
            return kDropText;
        }
    }
    return 0;
}

static Rect DropTarget(WindowRef window, Point point, unsigned kinds)
{
    Rect canvas = WindowCanvas(window);
    if(!gFocusMode)
        canvas.bottom -= 23;
    if(SplitPreview(window)) {
        short divider = EditorBounds(window).right;
        if(point.h >= divider)
            return (Rect){0};
        canvas.right = divider;
    }
    if(SidebarShown(window)) {
        Rect sidebar = canvas;
        sidebar.right = kSidebarWidth;
        if(PtInRect(point, &sidebar))
            return kinds & (kDropFile | kDropFolder) ? sidebar : (Rect){0};
        canvas.left = sidebar.right;
    }
    if((kinds & kDropFile) && PtInRect(point, &canvas))
        return canvas;
    if(!(kinds & kDropText))
        return (Rect){0};
    Rect view = EditorBounds(window);
    Rect outline = OutlineBounds(view);
    view.right = EmptyRect(&outline) ? view.right - kEditorScrollbarWidth : outline.left;
    Rect find = gFind.window == window ? FindBounds(window) : (Rect){0};
    Rect quick = gQuickOpen.window == window ? QuickOpenBounds(window) : (Rect){0};
    if(PtInRect(point, &view) && !PtInRect(point, &find) && !PtInRect(point, &quick))
        return view;
    return (Rect){0};
}

/* A null point inspects the items for tracking feedback without accepting them. */
static unsigned ProcessDrop(DragRef drag, WindowRef window, const Point *point)
{
    UInt16 count;
    if(CountDragItems(drag, &count) != noErr)
        return 0;
    unsigned accepted = 0;
    Editor *editor = GetDocument(window);
    for(unsigned i = 1; i <= count; ++i) {
        DragItemRef item;
        if(GetDragItemReferenceNumber(drag, i, &item) != noErr)
            continue;
        FSSpec file;
        long directory;
        FlavorType flavor;
        unsigned kind = DropItemKind(drag, item, &file, &directory, &flavor);
        if(kind == 0 || (kind == kDropText && count != 1))
            continue;
        if(point == NULL) {
            accepted |= kind;
            continue;
        }
        Rect target = DropTarget(window, *point, kind);
        if(EmptyRect(&target))
            continue;
        OSErr error;
        if(kind == kDropFile) {
            error = OpenDocument(NULL, &file);
        } else if(kind == kDropFolder) {
            error = WorkspaceAttachFolder(EditorWorkspace(editor), window, file.vRefNum, directory);
            if(error == noErr)
                SelectDocument(window);
            else
                WorkspaceOpenError(EditorWorkspace(editor), window, error);
        } else {
            Size limit = flavor == 'utf8' ? kMaxEncodedTextBytes : 2 * kDocumentTextLimit;
            Handle data = ReadDropData(drag, item, flavor, limit);
            if(data == NULL)
                continue;
            SetPortWindowPort(window);
            Boolean inserted = EditorDropText(editor, *point, data, flavor);
            DisposeHandle(data);
            if(inserted)
                SelectDocument(window);
            error = inserted ? noErr : dragNotAcceptedErr;
        }
        if(error == noErr)
            accepted |= kind;
    }
    return accepted;
}

static void ShowTextDropCaret(Rect caret)
{
    if(EqualRect(&gTextDrag.caret, &caret))
        return;
    if(!EmptyRect(&gTextDrag.caret))
        InvertRect(&gTextDrag.caret);
    if(!EmptyRect(&caret))
        InvertRect(&caret);
    gTextDrag.caret = caret;
#if TARGET_API_MAC_CARBON
    GrafPtr port;
    GetPort(&port);
    QDFlushPortBuffer((CGrafPtr)port, NULL);
#endif
}

static OSErr TrackTextDrag(WindowRef window, const EventRecord *event, RgnHandle region, DragRef drag)
{
    Handle text = EditorCopySelectedText(GetDocument(window));
    if(text == NULL)
        return memFullErr;
    HLock(text);
    OSErr error = AddDragItemFlavor(drag, 1, 'utxt', *text, GetHandleSize(text), 0);
    DisposeHandle(text);
    if(error != noErr)
        return error;
    Point origin = {0, 0};
    LocalToGlobal(&origin);
    OffsetRgn(region, origin.h, origin.v);
    gTextDrag.drag = drag;
    gTextDrag.source = window;
    error = TrackDrag(drag, event, region);
    SetPortWindowPort(window);
    ShowTextDropCaret((Rect){0});
    gTextDrag.drag = NULL;
    gTextDrag.source = NULL;
    return error;
}

static Boolean TrackSelectedText(WindowRef window, const EventRecord *event)
{
    if(event->modifiers & (shiftKey | cmdKey | controlKey))
        return false;
    Point point = event->where;
    GlobalToLocal(&point);
    Editor *editor = GetDocument(window);
    RgnHandle region = EditorTextDragRegion(editor, point);
    if(region == NULL)
        return false;
    Boolean tracking = WaitMouseMoved(event->where);
    if(tracking) {
        DragRef drag;
        if(NewDrag(&drag) == noErr) {
            TrackTextDrag(window, event, region, drag);
            DisposeDrag(drag);
        }
    }
    DisposeRgn(region);
    return tracking;
}

static OSErr TrackDrop(DragTrackingMessage message, WindowRef window, void *refcon, DragRef drag)
{
    (void)refcon;
    static unsigned kinds;
    static Rect highlight;
    if(message == kDragTrackingEnterHandler)
        highlight = (Rect){0};
    if(window == NULL || (message != kDragTrackingEnterWindow && message != kDragTrackingInWindow &&
                          message != kDragTrackingLeaveWindow))
        return noErr;
    GrafPtr port;
    GetPort(&port);
    SetPortWindowPort(window);
    if(gTextDrag.drag == drag && gTextDrag.source == window) {
        Point point;
        Rect caret = {0};
        if(message != kDragTrackingLeaveWindow && GetDragMouse(drag, &point, NULL) == noErr) {
            GlobalToLocal(&point);
            Rect target = DropTarget(window, point, kDropText);
            if(!EmptyRect(&target)) {
                SInt16 modifiers = 0;
                GetDragModifiers(drag, &modifiers, NULL, NULL);
                caret = EditorTextDropCaret(GetDocument(window), point, (modifiers & optionKey) != 0);
            }
        }
        ShowTextDropCaret(caret);
        SetPort(port);
        return noErr;
    }
    Rect target = {0};
    if(message != kDragTrackingLeaveWindow) {
        if(message == kDragTrackingEnterWindow)
            kinds = ProcessDrop(drag, window, NULL);
        Point point;
        if(GetDragMouse(drag, &point, NULL) == noErr) {
            GlobalToLocal(&point);
            target = DropTarget(window, point, kinds);
        }
    }
    if(!EqualRect(&target, &highlight)) {
        if(!EmptyRect(&highlight))
            HideDragHilite(drag);
        highlight = (Rect){0};
        if(!EmptyRect(&target)) {
            RgnHandle region = NewRgn();
            if(region != NULL) {
                RectRgn(region, &target);
                if(ShowDragHilite(drag, region, true) == noErr)
                    highlight = target;
                DisposeRgn(region);
            }
        }
    }
    SetPort(port);
    return noErr;
}

static OSErr ReceiveDrop(WindowRef window, void *refcon, DragRef drag)
{
    (void)refcon;
    Point point;
    if(GetDragMouse(drag, &point, NULL) != noErr)
        return dragNotAcceptedErr;
    GrafPtr port;
    GetPort(&port);
    SetPortWindowPort(window);
    GlobalToLocal(&point);
    Boolean accepted;
    if(gTextDrag.drag == drag && gTextDrag.source == window) {
        ShowTextDropCaret((Rect){0});
        Rect target = DropTarget(window, point, kDropText);
        SInt16 modifiers = 0;
        GetDragModifiers(drag, NULL, NULL, &modifiers);
        accepted = !EmptyRect(&target) &&
                   EditorDropSelection(GetDocument(window), point, (modifiers & optionKey) != 0);
    } else {
        accepted = ProcessDrop(drag, window, &point) != 0;
    }
    SetPort(port);
    return accepted != 0 ? noErr : dragNotAcceptedErr;
}

static void InvalidateQuickOpen(Rect before)
{
    Rect after = QuickOpenBounds(gQuickOpen.window);
    UnionRect(&before, &after, &after);
    SetPortWindowPort(gQuickOpen.window);
    InvalidateRect(&after);
}

static void AdvanceQuickOpen(void)
{
    if(!gQuickOpen.searching)
        return;
    Editor *editor = GetDocument(gQuickOpen.window);
    if(editor == NULL)
        return;
    unsigned previous = gQuickOpen.count;
    Rect before = QuickOpenBounds(gQuickOpen.window);
    gQuickOpen.searching = WorkspaceSearchBatch(EditorWorkspace(editor), &gQuickOpen.query,
                                               gQuickOpen.files, kQuickResultLimit, &gQuickOpen.count);
#if !TARGET_API_MAC_CARBON
    for(unsigned i = previous; i < gQuickOpen.count; ++i)
        gQuickOpen.filenameFonts[i] = WorkspaceFilenameFont(&gQuickOpen.files[i]);
#endif
    if(gQuickOpen.count != previous || (!gQuickOpen.searching && gQuickOpen.count == 0))
        InvalidateQuickOpen(before);
}

static void RefreshQuickOpen(void)
{
    Editor *editor = GetDocument(gQuickOpen.window);
    if(editor == NULL)
        return;
    Rect before = QuickOpenBounds(gQuickOpen.window);
    gQuickOpen.count = gQuickOpen.selected = 0;
    gQuickOpen.searching = gQuickOpen.query.length != 0 && WorkspaceBeginSearch(EditorWorkspace(editor));
    AdvanceQuickOpen();
    InvalidateQuickOpen(before);
}

static void DismissQuickOpen(void)
{
    if(!gQuickOpen.visible)
        return;
    WindowRef window = gQuickOpen.window;
    gQuickOpen.visible = false;
    gQuickOpen.searching = false;
    gQuickOpen.window = NULL;
    Editor *editor = GetDocument(window);
    if(editor != NULL) {
        SetPortWindowPort(window);
        EditorActivate(editor, window == FrontWindow());
        InvalidateWindow(window);
    }
}

static void ShowQuickOpen(WindowRef window)
{
    Editor *editor = GetDocument(window);
    if(editor == NULL)
        return;
    if(gQuickOpen.visible) {
        DismissQuickOpen();
        return;
    }
    memset(&gQuickOpen, 0, sizeof(gQuickOpen));
    gQuickOpen.visible = true;
    gQuickOpen.window = window;
    SetPortWindowPort(window);
    EditorActivate(editor, false);
    RefreshQuickOpen();
}

static void OpenQuickSelection(void)
{
    if(!gQuickOpen.visible || gQuickOpen.count == 0)
        return;
    WindowRef window = gQuickOpen.window;
    FSSpec file = gQuickOpen.files[gQuickOpen.selected];
    DismissQuickOpen();
    OpenDocument(window, &file);
}

#if !TARGET_API_MAC_CARBON
static IconSuiteRef gAboutIcons;

static pascal void DrawAboutIcon(DialogRef dialog, DialogItemIndex item)
{
    short type;
    Handle handle;
    Rect bounds;
    GetDialogItem(dialog, item, &type, &handle, &bounds);
    if(gAboutIcons != NULL)
        PlotIconSuite(&bounds, kAlignAbsoluteCenter, kTransformNone, gAboutIcons);
}
#endif

static void ShowAboutBox(void)
{
#if TARGET_API_MAC_CARBON
    short button;
    Str255 title;
    title[0] = snprintf((char *)title + 1, sizeof(title) - 1,
                        "Linewren %s", LINEWREN_VERSION);
    StandardAlert(kAlertNoteAlert, title,
                  "\pA quiet place to write.\r\rMarkdown and plain text for PowerPC Mac OS X.",
                  NULL, &button);
#else
    DialogRef dialog = GetNewDialog(128, NULL, (WindowPtr)-1);
    if(dialog == NULL)
        return;
    SetPortDialogPort(dialog);
    short type;
    Handle item;
    Rect bounds;
    GetDialogItem(dialog, 3, &type, &item, &bounds);
    Str255 title;
    title[0] = snprintf((char *)title + 1, sizeof(title) - 1,
                        "Linewren %s", LINEWREN_VERSION);
    SetDialogItemText(item, title);
    GetDialogItem(dialog, 2, &type, &item, &bounds);
    UserItemUPP drawIcon = NewUserItemUPP(DrawAboutIcon);
    gAboutIcons = NULL;
    GetIconSuite(&gAboutIcons, 128, svAllAvailableData);
    if(drawIcon != NULL)
        SetDialogItem(dialog, 2, type, (Handle)drawIcon, &bounds);
    SetDialogDefaultItem(dialog, 1);
    SetDialogCancelItem(dialog, 1);
    ShowWindow(GetDialogWindow(dialog));
    DrawDialog(dialog);
    short selected = 0;
    while(selected != 1)
        ModalDialog(NULL, &selected);
    if(gAboutIcons != NULL)
        DisposeIconSuite(gAboutIcons, true);
    gAboutIcons = NULL;
    if(drawIcon != NULL)
        DisposeUserItemUPP(drawIcon);
    DisposeDialog(dialog);
#endif
}

static void UpdateMenus(void)
{
    MenuRef fileMenu = GetMenu(kFileMenu);
    MenuRef editMenu = GetMenuHandle(kEditMenu);
    WindowRef window = FrontWindow();
    Editor *editor = GetDocument(window);
    Boolean hasEditor = editor != NULL;
    PreviewView *preview = FindPreview(window);
    Boolean hasPreviewWindow = preview != NULL && window != preview->owner;
    Editor *source = hasPreviewWindow ? GetDocument(preview->owner) : editor;
    Boolean split = preview != NULL && preview->window == preview->owner;
    Boolean html = preview != NULL && preview->html != NULL;
    Boolean canPreview = source != NULL && EditorIsMarkdown(source);
    MenuRef viewMenu = GetMenu(kViewMenu);
    CheckMenuItem(viewMenu, kSplitPreviewItem, split);
    CheckMenuItem(viewMenu, kWindowPreviewItem, preview != NULL && !split && !html);
    CheckMenuItem(viewMenu, kHTMLPreviewItem, html);
    if(gFocusMode) {
        DisableMenuItem(viewMenu, kSidebarItem);
        DisableMenuItem(viewMenu, kOutlineItem);
    } else {
        EnableMenuItem(viewMenu, kSidebarItem);
        EnableMenuItem(viewMenu, kOutlineItem);
    }
    if(!gFocusMode && (canPreview || split))
        EnableMenuItem(viewMenu, kSplitPreviewItem);
    else
        DisableMenuItem(viewMenu, kSplitPreviewItem);
    if(!gFocusMode && (canPreview || (preview != NULL && !split && !html)))
        EnableMenuItem(viewMenu, kWindowPreviewItem);
    else
        DisableMenuItem(viewMenu, kWindowPreviewItem);
    if(!gFocusMode && (html || (canPreview && HTMLPreviewAvailable())))
        EnableMenuItem(viewMenu, kHTMLPreviewItem);
    else
        DisableMenuItem(viewMenu, kHTMLPreviewItem);
    short family;
    if(EditorMonospaceFamily(&family))
        EnableMenuItem(viewMenu, kMonospaceItem);
    else
        DisableMenuItem(viewMenu, kMonospaceItem);
    CheckMenuItem(GetMenuHandle(kSpellingMenu), kLiveSpelling, gSettings.liveSpelling);
    if(hasEditor)
        EnableMenuItem(editMenu, kSpellingItem);
    else
        DisableMenuItem(editMenu, kSpellingItem);

    if(gSettings.recentCount > 0)
        EnableMenuItem(fileMenu, kOpenRecentItem);
    else
        DisableMenuItem(fileMenu, kOpenRecentItem);

    if((hasEditor || hasPreviewWindow) && !IsWindowCollapsed(window)) {
        EnableMenuItem(gWindowMenu, kZoomItem);
#if TARGET_API_MAC_CARBON
        EnableMenuItem(gWindowMenu, kMinimizeItem);
#endif
    } else {
        DisableMenuItem(gWindowMenu, kZoomItem);
#if TARGET_API_MAC_CARBON
        DisableMenuItem(gWindowMenu, kMinimizeItem);
#endif
    }

    if(hasEditor || hasPreviewWindow)
        EnableMenuItem(fileMenu, kCloseItem);
    else
        DisableMenuItem(fileMenu, kCloseItem);

    if(hasEditor) {
        EnableMenuItem(fileMenu, kOpenFolderItem);
        EnableMenuItem(fileMenu, kSaveItem);
        EnableMenuItem(fileMenu, kSaveAsItem);
        EnableMenuItem(fileMenu, kQuickOpenItem);
    } else {
        DisableMenuItem(fileMenu, kOpenFolderItem);
        DisableMenuItem(fileMenu, kSaveItem);
        DisableMenuItem(fileMenu, kSaveAsItem);
        DisableMenuItem(fileMenu, kQuickOpenItem);
    }
    EnableMenuItem(fileMenu, kOpenItem);
    if(hasEditor && WorkspaceCurrentFile(EditorWorkspace(editor)) != NULL)
        EnableMenuItem(fileMenu, kReloadItem);
    else
        DisableMenuItem(fileMenu, kReloadItem);

    if(hasEditor) {
        EnableMenuItem(editMenu, kCutItem);
        EnableMenuItem(editMenu, kCopyItem);
        EnableMenuItem(editMenu, kPasteItem);
        EnableMenuItem(editMenu, kClearItem);
        EnableMenuItem(editMenu, kSelectAllItem);
    } else {
        DisableMenuItem(editMenu, kCutItem);
        DisableMenuItem(editMenu, kCopyItem);
        DisableMenuItem(editMenu, kPasteItem);
        DisableMenuItem(editMenu, kClearItem);
        DisableMenuItem(editMenu, kSelectAllItem);
    }
    if(hasEditor && EditorCanUndo(editor))
        EnableMenuItem(editMenu, kUndoItem);
    else
        DisableMenuItem(editMenu, kUndoItem);
    if(hasEditor && EditorCanRedo(editor))
        EnableMenuItem(editMenu, kRedoItem);
    else
        DisableMenuItem(editMenu, kRedoItem);
    static const short markdownItems[] = {
        kBoldItem, kItalicItem, kLinkItem, kHeadingItem, kQuoteItem, kListItem, kTaskItem
    };
    for(unsigned i = 0; i < sizeof(markdownItems) / sizeof(*markdownItems); ++i) {
        if(hasEditor && EditorIsMarkdown(editor))
            EnableMenuItem(editMenu, markdownItems[i]);
        else
            DisableMenuItem(editMenu, markdownItems[i]);
    }
    for(short item = kFindItem; item <= kReplaceItem; ++item) {
        if(hasEditor)
            EnableMenuItem(editMenu, item);
        else
            DisableMenuItem(editMenu, item);
    }
}

static void DoEditCommand(short item)
{
    WindowRef window = FrontWindow();
    Editor *editor;

    if(window == NULL)
        return;
    if(GetWindowKind(window) < 0) {
#if !TARGET_API_MAC_CARBON
        if(item != kRedoItem)
            SystemEdit(item - 1);
#endif
        return;
    }

    editor = GetDocument(window);
    if(editor == NULL)
        return;

    SetPortWindowPort(window);
    EditorCommand(editor, item);
    InvalidateFooter(window);
}

static void CloseFind(void)
{
    WindowRef window = gFind.window;
    if(window != NULL) {
        Rect bounds = FindBounds(window);
        gFind.window = NULL;
        SetPortWindowPort(window);
        InvalidateRect(&bounds);
    }
}

static void RunFind(WindowRef window, short direction)
{
    SetPortWindowPort(window);
    gFind.count = EditorSearch(GetDocument(window), &gFindText, direction, &gFind.ordinal);
    Rect bounds = FindBounds(window);
    InvalidateRect(&bounds);
}

static void FocusFindField(Boolean replace)
{
    gFind.replaceField = replace;
    gFind.caret = replace ? gReplaceText.length : gFindText.length;
    gFind.selectAll = gFind.caret != 0;
}

static void ShowFind(WindowRef window, Boolean replace)
{
    if(gFind.window != window)
        CloseFind();
    if(gFind.window == NULL)
        gFind.expanded = false;
    gFind.window = window;
    gFind.expanded |= replace;
    FocusFindField(replace);
    RunFind(window, 0);
}

static void ReplaceFound(Boolean all)
{
    if(gFind.count == 0)
        return;
    WindowRef window = gFind.window;
    SetPortWindowPort(window);
    EditorReplaceText(GetDocument(window), &gFindText, &gReplaceText, all);
    RunFind(window, 0);
}

static Rect FindBounds(WindowRef window)
{
    Rect view = DocumentBounds(window);
    short right = view.right - kEditorScrollbarWidth - kPanelInset;
    short left = right - kPanelWidth;
    if(left < view.left - 12)
        left = view.left - 12;
    short top = view.top + kPanelInset;
    Rect bounds = {top, left, top + (gFind.expanded ? 2 * kFindRow : kFindRow), right};
    return bounds;
}

static Rect FindField(Rect bounds, Boolean replace)
{
    short top = bounds.top + (replace ? kFindRow : 0);
    Rect field = {top + 3, bounds.left + 20, top + kFindRow - 3, bounds.right - 127};
    return field;
}

static void DrawPanel(Rect bounds, const EditorTheme *theme)
{
    RGBBackColor(&theme->panel);
    EraseRect(&bounds);
    RGBForeColor(&theme->divider);
    FrameRect(&bounds);
    TextFont(0);
    TextSize(11);
    TextFace(normal);
    TextMode(srcCopy);
}

static void DrawPanelField(Rect field, const SearchField *text, ConstStr255Param hint,
                           unsigned caret, Boolean focused, Boolean selected,
                           const EditorTheme *theme)
{
    static const RGBColor focus = {0x6666, 0x8888, 0xbaba};
    RGBBackColor(&theme->page);
    EraseRect(&field);
    RGBForeColor(focused ? &focus : &theme->divider);
    FrameRect(&field);
    short width = field.right - field.left - 10;
    short x = field.left + 5, baseline = field.bottom - 5;
    short textWidth = 0, caretX = -2;
    if(text->length == 0) {
        RGBForeColor(&theme->secondary);
        MoveTo(x, baseline);
        DrawString(hint);
    } else {
        ATSUStyle style;
        if(ATSUCreateStyle(&style) == noErr) {
            ATSUFontID font;
            Fixed size = 11L << 16;
            ATSUAttributeTag tags[] = {kATSUFontTag, kATSUSizeTag, kATSUColorTag};
            ByteCount sizes[] = {sizeof(font), sizeof(size), sizeof(theme->text)};
            ATSUAttributeValuePtr values[] = {&font, &size, (void *)&theme->text};
            ATSUTextLayout layout;
            UniCharCount length = text->length;
            if(ATSUFONDtoFontID(WorkspaceLabelFont(), normal, &font) == noErr &&
               ATSUSetAttributes(style, 3, tags, sizes, values) == noErr &&
               ATSUCreateTextLayoutWithTextPtr(text->text, 0, length, length, 1, &length,
                                               &style, &layout) == noErr) {
                ATSUSetTransientFontMatching(layout, true);
                ATSUTextMeasurement after;
                if(ATSUMeasureText(layout, 0, length, NULL, &after, NULL, NULL) == noErr)
                    textWidth = after >> 16;
                if(focused && caret != 0) {
                    ATSUCaret position, other;
                    Boolean split;
                    if(ATSUOffsetToPosition(layout, caret, caret < length, &position, &other, &split) == noErr)
                        caretX = position.fX >> 16;
                }
                short scroll = caretX > width ? caretX - width : 0;
                RgnHandle clip = NewRgn();
                if(clip != NULL) {
                    Rect inner = field;
                    InsetRect(&inner, 3, 1);
                    GetClip(clip);
                    ClipRect(&inner);
                    ATSUDrawText(layout, 0, length, (Fixed)(x - scroll) * 65536,
                                 (Fixed)baseline * 65536);
                    SetClip(clip);
                    DisposeRgn(clip);
                }
                caretX -= scroll;
                ATSUDisposeTextLayout(layout);
            }
            ATSUDisposeStyle(style);
        }
    }
    if(textWidth > width)
        textWidth = width;
    if(focused && selected) {
        Rect selection = {field.top + 2, x, field.bottom - 2,
                          x + textWidth};
        InvertRect(&selection);
    } else if(focused) {
        x += caretX;
        Rect cursor = {field.top + 3, x, field.bottom - 3, x + 2};
        RGBForeColor(&theme->caret);
        PaintRect(&cursor);
    }
}

static void DrawFind(WindowRef window, const EditorTheme *theme)
{
    Rect bounds = FindBounds(window);
    DrawPanel(bounds, theme);
    DrawPanelField(FindField(bounds, false), &gFindText, "\pFind",
                   gFind.caret, !gFind.replaceField, gFind.selectAll, theme);
    if(gFind.expanded)
        DrawPanelField(FindField(bounds, true), &gReplaceText, "\pReplace",
                       gFind.caret, gFind.replaceField, gFind.selectAll, theme);
    RGBBackColor(&theme->panel);
    RGBForeColor(&theme->text);
    short baseline = bounds.top + 16;
    MoveTo(bounds.left + 6, baseline);
    DrawString(gFind.expanded ? "\pv" : "\p>");
    Str31 status = "\p";
    if(gFind.count)
        status[0] = snprintf((char *)status + 1, sizeof(status) - 1, "%u/%u",
                             gFind.ordinal, gFind.count);
    else if(gFindText.length)
        memcpy(status, "\pNo matches", 11);
    MoveTo(bounds.right - 121, baseline);
    DrawString(status);
    for(short i = 0; i < 2; ++i) {
        short x = bounds.right - 45 + i * 18;
        short tip = baseline - (i ? 1 : 9);
        short tail = baseline - (i ? 9 : 1);
        MoveTo(x, tail);
        LineTo(x, tip);
        MoveTo(x - 3, tip + (i ? -3 : 3));
        LineTo(x, tip);
        LineTo(x + 3, tip + (i ? -3 : 3));
    }
    MoveTo(bounds.right - 13, baseline - 8);
    LineTo(bounds.right - 6, baseline - 1);
    MoveTo(bounds.right - 6, baseline - 8);
    LineTo(bounds.right - 13, baseline - 1);
    if(gFind.expanded) {
        MoveTo(bounds.right - 118, baseline + kFindRow);
        DrawString("\pReplace");
        MoveTo(bounds.right - 59, baseline + kFindRow);
        DrawString("\pReplace All");
    }
    RGBBackColor(&theme->page);
    TextMode(srcOr);
}

static void ClickFind(Rect bounds, Point point)
{
    Boolean secondRow = point.v >= bounds.top + kFindRow;
    WindowRef window = gFind.window;
    if(point.h < bounds.left + 18) {
        gFind.expanded = !gFind.expanded;
        FocusFindField(gFind.expanded);
        InvalidateRect(&bounds);
        Rect updated = FindBounds(window);
        InvalidateRect(&updated);
    } else if(!secondRow && point.h >= bounds.right - 18) {
        CloseFind();
    } else if(!secondRow && point.h >= bounds.right - 54) {
        RunFind(window, point.h < bounds.right - 36 ? -1 : 1);
    } else if(secondRow && point.h >= bounds.right - 123) {
        ReplaceFound(point.h >= bounds.right - 64);
    } else {
        Rect field = FindField(bounds, secondRow);
        if(!PtInRect(point, &field))
            return;
        FocusFindField(secondRow);
        gFind.selectAll = false;
        InvalidateRect(&bounds);
    }
}

static unsigned FieldPrevious(const SearchField *field, unsigned offset)
{
    if(offset == 0)
        return 0;
    return offset - ((field->text[offset - 1] & 0xfc00) == 0xdc00 ? 2 : 1);
}

static void EditFindText(SearchField *field, const UniChar *insert, unsigned length, unsigned remove)
{
    unsigned start = gFind.selectAll ? 0 : gFind.caret - remove;
    if(gFind.selectAll)
        remove = field->length;
    unsigned remaining = field->length - start - remove;
    if(length > kSearchFieldLimit - start - remaining)
        return;
    memmove(field->text + start + length, field->text + start + remove,
            remaining * sizeof(UniChar));
    if(length != 0)
        memcpy(field->text + start, insert, length * sizeof(UniChar));
    field->length = start + length + remaining;
    gFind.caret = start + length;
    gFind.selectAll = false;
    RunFind(gFind.window, 0);
}

static Boolean FindKey(const EventRecord *event)
{
    WindowRef window = gFind.window;
    if(window == NULL || window != FrontWindow())
        return false;
    SetPortWindowPort(window);
    unsigned char key = event->message & charCodeMask;
    SearchField *text = gFind.replaceField ? &gReplaceText : &gFindText;
    if(event->modifiers & cmdKey) {
        if(key == 'a' || key == 'A') {
            FocusFindField(gFind.replaceField);
        } else if(key == 'v' || key == 'V') {
            Handle scrap = NewHandle(0);
            if(scrap != NULL) {
                long size = ReadScrap(scrap, 'utxt');
                UniChar roman[kSearchFieldLimit];
                const UniChar *input = (const UniChar *)*scrap;
                unsigned count = 0;
                if(size > 0 && size % sizeof(UniChar) == 0) {
                    count = size / sizeof(UniChar);
                    if(count != 0 && *input == 0xfeff) {
                        ++input;
                        --count;
                    }
                } else {
                    size = ReadScrap(scrap, 'TEXT');
                    if(size > 0 && size <= kSearchFieldLimit)
                        count = EditorDecodeRoman(*scrap, size, roman);
                    input = roman;
                }
                unsigned length = 0;
                while(length < count && length < kSearchFieldLimit && input[length] >= ' ')
                    ++length;
                if(length != 0 && (input[length - 1] & 0xfc00) == 0xd800)
                    --length;
                if(length != 0) {
                    HLock(scrap);
                    EditFindText(text, input, length, 0);
                    HUnlock(scrap);
                }
                DisposeHandle(scrap);
            }
        } else if(key == 'g' || key == 'G') {
            RunFind(window, (event->modifiers & shiftKey) ? -1 : 1);
        } else {
            return false;
        }
    } else if(key == 0x1b) {
        CloseFind();
        return true;
    } else if(key == '\t' && gFind.expanded) {
        FocusFindField(!gFind.replaceField);
    } else if(key == '\r' || key == 3) {
        if(gFind.replaceField && !(event->modifiers & shiftKey))
            ReplaceFound(false);
        else
            RunFind(window, (event->modifiers & shiftKey) ? -1 : 1);
    } else if(key == 0x1e || key == 0x1f) {
        RunFind(window, key == 0x1e ? -1 : 1);
    } else if(key == 0x1c || key == 0x1d) {
        if(gFind.selectAll)
            gFind.caret = key == 0x1c ? 0 : text->length;
        else if(key == 0x1c && gFind.caret > 0)
            gFind.caret = FieldPrevious(text, gFind.caret);
        else if(key == 0x1d && gFind.caret < text->length)
            gFind.caret += (text->text[gFind.caret] & 0xfc00) == 0xd800 ? 2 : 1;
        gFind.selectAll = false;
    } else if(key == 8) {
        EditFindText(text, NULL, 0, gFind.caret - FieldPrevious(text, gFind.caret));
    } else if(key >= ' ' && key != 127) {
        UniChar ch;
        if(EditorDecodeKey(key, &ch))
            EditFindText(text, &ch, 1, 0);
    }
    Rect bounds = FindBounds(window);
    InvalidateRect(&bounds);
    return true;
}

static void ApplyTypography(void)
{
    GrafPtr port;
    GetPort(&port);
    EditorTypography typography = SourceTypography();
    for(WindowRef window = FirstWindow(); window != NULL; window = GetNextWindow(window)) {
        Editor *editor = GetDocument(window);
        if(editor != NULL) {
            SetPortWindowPort(window);
            EditorSetTypography(editor, typography);
        }
    }
    for(PreviewView *preview = gPreviews; preview != NULL; preview = preview->next) {
        if(preview->reader != NULL) {
            SetPortWindowPort(preview->window);
            EditorSetTypography(preview->reader, gTypography);
        }
    }
    SetPort(port);
    UpdateTypographyMenus();
    UpdateThemeMenu();
}

static void DoTypographyCommand(short menu, short item)
{
    EditorTypography typography = gTypography;
    short fontItem = gFontItem;
    if(menu == kFontMenu) {
        if(item < 1 || item > CountMenuItems(gFontMenu) ||
           (item == gFontItem && !gSettings.monospace))
            return;
        Str255 name, resolved;
        GetMenuItemText(gFontMenu, item, name);
        GetFNum(name, &typography.family);
        if(typography.family == 0) {
            GetFontName(0, resolved);
            if(!EqualString(name, resolved, false, true)) {
                SysBeep(1);
                return;
            }
        }
        if(!EditorFontAvailable(typography.family)) {
            SysBeep(1);
            return;
        }
        fontItem = item;
        gSettings.monospace = false;
    } else {
        short size = SizeItem(gTypography.points);
        if(item == kLargerItem)
            item = size + 1;
        else if(item == kSmallerItem)
            item = size - 1;
        if(item < kFirstSizeItem || item > CountMenuItems(gSizeMenu) || item == size)
            return;
        typography.points = kSizes[item - kFirstSizeItem];
    }

    gFontItem = fontItem;
    gTypography = typography;
    ApplyTypography();
}

static void DoMenuCommand(long command)
{
    short menu = (unsigned long)command >> 16;
    short item = command & 0xffff;
    WindowRef window;

    if(gQuickOpen.visible && !(menu == kFileMenu && item == kQuickOpenItem))
        DismissQuickOpen();
    if(command != 0 && !(menu == kEditMenu && item >= kFindItem && item <= kReplaceItem))
        CloseFind();

    if(menu == kAppleMenu) {
        if(item == kAboutItem)
            ShowAboutBox();
#if !TARGET_API_MAC_CARBON
        else {
            Str255 name;
            GetMenuItemText(GetMenu(kAppleMenu), item, name);
            OpenDeskAcc(name);
        }
#endif
    } else if(menu == kFileMenu) {
        switch(item) {
            case kNewItem: NewDocument(NULL); break;
            case kCloseItem:
                window = FrontWindow();
                if(window != NULL) {
#if !TARGET_API_MAC_CARBON
                    if(GetWindowKind(window) < 0)
                        CloseDeskAcc(GetWindowKind(window));
                    else
#endif
                    if(CanClose(window))
                        CloseDocument(window);
                }
                break;
            case kQuitItem:
                gRunning = false;
                for(window = FrontWindow(); window != NULL;) {
                    WindowRef next = GetNextWindow(window);
                    if(!CanClose(window)) {
                        gRunning = true;
                        break;
                    }
                    window = next;
                }
                break;
            case kOpenFolderItem:
            case kOpenItem:
            case kOpenMacRomanItem:
            case kReloadItem:
            case kQuickOpenItem:
            case kSaveItem:
            case kSaveAsItem: {
                window = FrontWindow();
                Editor *editor = GetDocument(window);
                if(item == kOpenItem || item == kOpenMacRomanItem) {
                    ChooseDocument(window, item == kOpenMacRomanItem);
                } else if(editor != NULL) {
                    if(item == kQuickOpenItem)
                        ShowQuickOpen(window);
                    else if(item == kOpenFolderItem)
                        WorkspaceChooseFolder(EditorWorkspace(editor), window);
                    else if(item == kReloadItem)
                        WorkspaceReload(editor, window);
                    else if(WorkspaceSave(editor, window, item == kSaveAsItem))
                        RememberDocument(editor);
                }
                break;
            }
        }
    } else if(menu == kEditMenu) {
        WindowRef front = FrontWindow();
        Editor *editor = GetDocument(front);
        if(editor != NULL && (item == kFindItem || item == kReplaceItem)) {
            if(item == kFindItem && gFind.window != front)
                EditorFindSelection(editor, &gFindText);
            ShowFind(front, item == kReplaceItem);
        } else if(editor != NULL && (item == kFindNextItem || item == kFindPreviousItem))
            RunFind(front, item == kFindPreviousItem ? -1 : 1);
        else
            DoEditCommand(item);
        if(editor != NULL) {
            SetPortWindowPort(front);
            InvalidateFooter(front);
        }
    } else if(menu == kSpellingMenu) {
        WindowRef front = FrontWindow();
        Editor *editor = GetDocument(front);
        if(editor != NULL) {
            HiliteMenu(0);
            SetPortWindowPort(front);
            if(item == kReviewSpelling)
                EditorReviewSpelling(editor, front, SpellingLanguageLabel, ChooseSpellingLanguage);
            else if(item == kCheckSpelling)
                EditorCheckSpelling(editor, front);
            else if(item == kLiveSpelling) {
                gSettings.liveSpelling = !gSettings.liveSpelling;
                for(WindowRef window = FirstWindow(); window != NULL; window = GetNextWindow(window)) {
                    Editor *document = GetDocument(window);
                    if(document != NULL)
                        EditorSetLiveSpelling(document, gSettings.liveSpelling);
                }
                SettingsSave(&gSettings);
            }
            SetPortWindowPort(front);
            InvalidateFooter(front);
        }
    } else if(menu == kRecentMenu) {
        if(item >= 1 && (unsigned)item <= gSettings.recentCount) {
            FSSpec file = gSettings.recent[item - 1];
            OSErr error = OpenDocument(NULL, &file);
            if(error == fnfErr || error == dirNFErr || error == nsvErr) {
                --gSettings.recentCount;
                memmove(gSettings.recent + item - 1, gSettings.recent + item,
                        (gSettings.recentCount - (item - 1)) * sizeof(file));
            }
        } else if((unsigned)item == gSettings.recentCount + 2) {
            gSettings.recentCount = 0;
        }
    } else if(menu == kWindowMenu) {
        window = FrontWindow();
        Boolean managed = GetDocument(window) != NULL || IsPreviewWindow(window);
        if(item == kZoomItem && managed && !IsWindowCollapsed(window)) {
#if TARGET_API_MAC_CARBON
            ZoomDocument(window, inZoomOut);
#else
            SetPortWindowPort(window);
            Rect current = WindowCanvas(window), standard = {0};
            Point origin = {0, 0};
            LocalToGlobal(&origin);
            OffsetRect(&current, origin.h, origin.v);
            GetWindowStandardState(window, &standard);
            ZoomDocument(window, EqualRect(&current, &standard) ? inZoomIn : inZoomOut);
#endif
#if TARGET_API_MAC_CARBON
        } else if(item == kMinimizeItem && managed) {
            CollapseWindow(window, true);
#endif
        } else if(item >= kFirstDocumentItem) {
            short remaining = item - kFirstDocumentItem;
            for(window = FirstWindow(); window != NULL; window = GetNextWindow(window)) {
                if((GetDocument(window) != NULL || (!gFocusMode && IsPreviewWindow(window))) &&
                   remaining-- == 0) {
                    SelectDocument(window);
                    break;
                }
            }
        }
    } else if(menu == kFontMenu || menu == kSizeMenu) {
        DoTypographyCommand(menu, item);
    } else if(menu == kViewMenu && (item == kSplitPreviewItem || item == kWindowPreviewItem ||
                                   item == kHTMLPreviewItem)) {
        TogglePreview(FrontWindow(), item);
        UpdateMenus();
    } else if(menu == kViewMenu && item == kMonospaceItem) {
        short family;
        if(EditorMonospaceFamily(&family)) {
            gSettings.monospace = !gSettings.monospace;
            ApplyTypography();
        }
    } else if(menu == kViewMenu && (item == kFocusItem ||
                                   (!gFocusMode && (item == kSidebarItem || item == kOutlineItem)))) {
        if(item == kSidebarItem)
            gSidebarVisible = !gSidebarVisible;
        else if(item == kFocusItem)
            gFocusMode = !gFocusMode;
        else
            gSettings.outlineVisible = !gSettings.outlineVisible;
        ApplyViewLayout();
        if(item == kFocusItem)
            UpdatePreviewVisibility();
    } else if(menu == kViewMenu && item == kTypewriterItem) {
        gSettings.typewriter = !gSettings.typewriter;
        GrafPtr port;
        GetPort(&port);
        for(window = FrontWindow(); window != NULL; window = GetNextWindow(window)) {
            Editor *editor = GetDocument(window);
            if(editor != NULL) {
                SetPortWindowPort(window);
                EditorSetTypewriter(editor, gSettings.typewriter);
            }
        }
        SetPort(port);
        UpdateThemeMenu();
    } else if(menu == kViewMenu &&
              (item == kLineFocusItem || item == kParagraphFocusItem)) {
        unsigned selected = item == kLineFocusItem ? kEditorFocusLine : kEditorFocusParagraph;
        gSettings.focusMode = gSettings.focusMode == selected ? kEditorFocusNone : selected;
        GrafPtr port;
        GetPort(&port);
        for(window = FrontWindow(); window != NULL; window = GetNextWindow(window)) {
            Editor *editor = GetDocument(window);
            if(editor != NULL) {
                SetPortWindowPort(window);
                EditorSetFocusMode(editor, gSettings.focusMode);
            }
        }
        SetPort(port);
        UpdateThemeMenu();
    } else if(menu == kViewMenu && item >= kFirstCounterItem &&
              item <= kFirstCounterItem + kCounterHidden) {
        gSettings.counter = item - kFirstCounterItem;
        GrafPtr port;
        GetPort(&port);
        for(window = FrontWindow(); window != NULL; window = GetNextWindow(window)) {
            if(GetDocument(window) != NULL) {
                SetPortWindowPort(window);
                InvalidateFooter(window);
            }
        }
        SetPort(port);
        UpdateThemeMenu();
    } else if(menu == kViewMenu && (item == kLightTheme || item == kDarkTheme) && item != gTheme) {
        GrafPtr port;
        GetPort(&port);
        gTheme = item;
        UpdateThemeMenu();
        for(window = FrontWindow(); window != NULL; window = GetNextWindow(window)) {
            Editor *editor = GetDocument(window);
            if(editor != NULL) {
                SetPortWindowPort(window);
                EditorSetTheme(editor, &kThemes[gTheme - 1]);
                InvalidateWindow(window);
            }
        }
        for(PreviewView *preview = gPreviews; preview != NULL; preview = preview->next) {
            SetPortWindowPort(preview->window);
            if(preview->html != NULL) {
                preview->checked = false;
                if(!gFocusMode)
                    RefreshPreview(preview);
            } else {
                EditorSetTheme(preview->reader, &kThemes[gTheme - 1]);
            }
            InvalidateWindow(preview->window);
        }
        SetPort(port);
    }
    HiliteMenu(0);
}

static void FooterCounter(Editor *editor, Str255 label)
{
    label[0] = 0;
    if(gFocusMode || gSettings.counter == kCounterHidden)
        return;
    Boolean characters = gSettings.counter == kCounterCharacters;
    size_t count = characters ? EditorCharacterCount(editor) : EditorWordCount(editor);
    label[0] = snprintf((char *)label + 1, 255, "%lu %s%s", (unsigned long)count,
                        characters ? "character" : "word", count == 1 ? "" : "s");
}

#if TARGET_API_MAC_CARBON
static CFStringRef LanguageName(CFStringRef language)
{
    const struct { CFStringRef code, name; } names[] = {
        {CFSTR("en"), CFSTR("English")}, {CFSTR("en_US"), CFSTR("English (US)")},
        {CFSTR("en_GB"), CFSTR("English (UK)")}, {CFSTR("en_AU"), CFSTR("English (Australia)")},
        {CFSTR("en_CA"), CFSTR("English (Canada)")}, {CFSTR("nl"), CFSTR("Dutch")},
        {CFSTR("fr"), CFSTR("French")}, {CFSTR("de"), CFSTR("German")},
        {CFSTR("it"), CFSTR("Italian")}, {CFSTR("pt"), CFSTR("Portuguese")},
        {CFSTR("pt_PT"), CFSTR("Portuguese (Portugal)")}, {CFSTR("pt_BR"), CFSTR("Portuguese (Brazil)")},
        {CFSTR("es"), CFSTR("Spanish")}, {CFSTR("sv"), CFSTR("Swedish")},
        {CFSTR("Multilingual"), CFSTR("Multilingual")}
    };
    for(unsigned i = 0; i < sizeof(names) / sizeof(*names); ++i) {
        if(CFEqual(language, names[i].code))
            return names[i].name;
    }
    return language;
}
#endif

static void SpellingLanguageLabel(Editor *editor, Str255 label)
{
    label[0] = 0;
#if TARGET_API_MAC_CARBON
    CFStringRef language = EditorSpellingLanguage(editor);
    if(language != NULL &&
       !CFStringGetPascalString(LanguageName(language), label, 256, kCFStringEncodingMacRoman) &&
       !CFStringGetPascalString(language, label, 256, kCFStringEncodingMacRoman))
        memcpy(label, "\pSpelling Language", sizeof("\pSpelling Language"));
#else
    ConstStr255Param name = EditorSpellingLanguage(editor) == kSpellingRussian ? "\pRussian" : "\pEnglish (US)";
    memcpy(label, name, name[0] + 1);
#endif
}

static void FooterLanguage(Editor *editor, Str255 label)
{
    if(gFocusMode)
        label[0] = 0;
    else
        SpellingLanguageLabel(editor, label);
}

#if !TARGET_API_MAC_CARBON
static void AppendClassicSpellingLanguages(MenuRef menu)
{
    AppendMenu(menu, "\pEnglish;Russian");
    SetMenuItemText(menu, 1, "\pEnglish (US)");
}
#endif

static Boolean ChooseSpellingLanguage(Editor *editor, WindowRef window, Point point)
{
    MenuRef menu = NewMenu(140, "\pSpelling Language");
    if(menu == NULL)
        return false;
    short selected = 1;
#if TARGET_API_MAC_CARBON
    CFArrayRef languages = SpellingCopyLanguages();
    CFStringRef current = EditorSpellingLanguage(editor);
    CFMutableArrayRef choices = CFArrayCreateMutable(NULL, 0, &kCFTypeArrayCallBacks);
    if(languages != NULL && choices != NULL) {
        for(CFIndex i = 0; i < CFArrayGetCount(languages); ++i) {
            CFStringRef language = CFArrayGetValueAtIndex(languages, i);
            OSStatus error = AppendMenuItemTextWithCFString(menu, LanguageName(language), 0, 0, NULL);
            if(error != noErr)
                continue;
            CFArrayAppendValue(choices, language);
            if(current != NULL && CFEqual(current, language))
                selected = CountMenuItems(menu);
        }
    }
#else
    selected = EditorSpellingLanguage(editor) == kSpellingRussian ? 2 : 1;
    AppendClassicSpellingLanguages(menu);
#endif
    short item = 0;
    if(CountMenuItems(menu) != 0) {
        CheckMenuItem(menu, selected, true);
        InsertMenu(menu, hierMenu);
        long choice = PopUpMenuSelect(menu, point.v, point.h, selected);
        if((choice >> 16) == 140)
            item = (short)choice;
        DeleteMenu(140);
    }
    DisposeMenu(menu);
    Boolean changed = false;
#if TARGET_API_MAC_CARBON
    if(item > 0 && choices != NULL && item <= CFArrayGetCount(choices)) {
        CFStringRef language = CFArrayGetValueAtIndex(choices, item - 1);
        CFStringRef override = EditorSpellingOverride(editor);
        if(override == NULL || !CFEqual(override, language)) {
            if(SpellingLanguageSupported(language)) {
                changed = current == NULL || !CFEqual(current, language);
                EditorSetSpellingLanguage(editor, language);
                const FSSpec *file = WorkspaceCurrentFile(EditorWorkspace(editor));
                if(file != NULL && !SpellingSaveFileLanguage(file, language))
                    SysBeep(1);
                InvalidateFooter(window);
            } else {
                SysBeep(1);
            }
        }
    }
    if(choices != NULL)
        CFRelease(choices);
    if(languages != NULL)
        CFRelease(languages);
#else
    if(item == 1 || item == 2) {
        ClassicSpellingLanguage language = item == 2 ? kSpellingRussian : kSpellingEnglish;
        changed = language != EditorSpellingLanguage(editor);
        EditorSetSpellingLanguage(editor, language);
        if(!WorkspaceRememberSpelling(editor))
            SysBeep(1);
        InvalidateFooter(window);
    }
#endif
    return changed;
}

static unsigned OutlineRows(Rect bounds)
{
    short height = bounds.bottom - bounds.top - kOutlineFirstRow - kOutlinePager;
    return height > 0 ? height / kOutlineRowHeight : 0;
}

static void DrawOutline(Editor *editor, Rect bounds, const EditorTheme *theme)
{
    RGBBackColor(&theme->page);
    EraseRect(&bounds);

    TextFont(WorkspaceLabelFont());
    TextSize(10);
    TextFace(normal);
    TextMode(srcCopy);

    unsigned rows = OutlineRows(bounds);
    unsigned count = EditorOutlineCount(editor);
    unsigned first = EditorOutlinePage(editor, rows, 0);
    unsigned current = EditorOutlineCurrent(editor);
    if(count == 0) {
        RGBForeColor(&theme->secondary);
        MoveTo(bounds.left + 10, bounds.top + kOutlineFirstRow + 11);
        DrawString("\pNo headings");
    }
    for(unsigned row = 0; row < rows && first + row < count; ++row) {
        Str255 label;
        unsigned level = 1;
        if(!EditorOutlineLabel(editor, first + row, label, &level))
            continue;
        short top = bounds.top + kOutlineFirstRow + row * kOutlineRowHeight;
        short x = bounds.left + 10 + (level - 1) * 5;
        Boolean active = first + row == current;
        RGBForeColor(active ? &theme->text : &theme->secondary);
        if(active) {
            Rect tick = {top + 4, bounds.left + 4, top + 12, bounds.left + 6};
            PaintRect(&tick);
        }
        TruncString(bounds.right - x - 8, label, smTruncEnd);
        MoveTo(x, top + 11);
        DrawString(label);
    }
    RGBForeColor(&theme->secondary);
    if(first != 0) {
        MoveTo(bounds.left + 9, bounds.bottom - 8);
        DrawString("\pPrevious");
    }
    if(first + rows < count) {
        MoveTo(bounds.right - 33, bounds.bottom - 8);
        DrawString("\pNext");
    }
    TextMode(srcOr);
    RGBBackColor(&theme->page);
    RGBForeColor(&theme->text);
}

static void ClickOutline(Editor *editor, Rect bounds, Point point)
{
    unsigned rows = OutlineRows(bounds);
    if(point.v >= bounds.bottom - kOutlinePager) {
        EditorOutlinePage(editor, rows, point.h < (bounds.left + bounds.right) / 2 ? -1 : 1);
        InvalidateRect(&bounds);
    } else if(point.v >= bounds.top + kOutlineFirstRow) {
        unsigned row = (point.v - bounds.top - kOutlineFirstRow) / kOutlineRowHeight;
        if(row < rows)
            EditorJumpToHeading(editor, EditorOutlinePage(editor, rows, 0) + row);
    }
}

static Boolean NeedsPaint(const Rect *bounds, RgnHandle region)
{
    return region == NULL || RectInRgn(bounds, region);
}

/* The text surface paints its own background in the offscreen buffer. */
static void EraseMargins(Rect area, Rect view)
{
    Rect top = {area.top, area.left, view.top, area.right};
    Rect left = {view.top, area.left, view.bottom, view.left};
    Rect right = {view.top, view.right, view.bottom, area.right};
    Rect bottom = {view.bottom, area.left, area.bottom, area.right};
    EraseRect(&top);
    EraseRect(&left);
    EraseRect(&right);
    EraseRect(&bottom);
}

static void DrawPreview(PreviewView *preview, const EditorTheme *theme, RgnHandle region)
{
    Boolean split = preview->window == preview->owner;
    Rect view = PreviewBounds(preview->window, split);
    Rect canvas = WindowCanvas(preview->window);
    if(split) {
        canvas.left = EditorBounds(preview->owner).right;
        if(!gFocusMode)
            canvas.bottom -= 23;
    }
    if(!NeedsPaint(&canvas, region))
        return;
    RGBBackColor(&theme->page);
    EraseMargins(canvas, view);
    if(split) {
        short divider = PreviewDivider(preview->window);
        RGBForeColor(&theme->divider);
        PenNormal();
        MoveTo(divider, view.top - 6);
        LineTo(divider, view.bottom);
    }
    if(!preview->ready) {
        TextFont(WorkspaceLabelFont());
        TextSize(10);
        TextFace(normal);
        TextMode(srcOr);
        RGBForeColor(&theme->secondary);
        EraseRect(&view);
        Str255 label;
        ConstStr255Param status = EditorIsMarkdown(GetDocument(preview->owner))
            ? "\pPreview unavailable" : "\pOpen a Markdown document to preview it";
        memcpy(label, status, status[0] + 1);
        TruncString(view.right - view.left - 8, label, smTruncEnd);
        MoveTo(view.left, view.top + 12);
        DrawString(label);
    }
    if(preview->ready && NeedsPaint(&view, region)) {
        if(preview->html != NULL)
            HTMLPreviewDraw(preview->html, region);
        else
            EditorDraw(preview->reader, region);
    }
}

static void DrawDocument(WindowRef window)
{
    Editor *editor = GetDocument(window);
    PreviewView *preview = FindPreview(window);
    SetPortWindowPort(window);
    BeginUpdate(window);
#if TARGET_API_MAC_CARBON
    if(gPaintRegion == NULL)
        gPaintRegion = NewRgn();
    RgnHandle region = gPaintRegion != NULL
        ? GetPortVisibleRegion(GetWindowPort(window), gPaintRegion) : NULL;
#else
    GrafPtr port;
    GetPort(&port);
    RgnHandle region = port->visRgn;
#endif
    Rect canvas = WindowCanvas(window);
    const EditorTheme *theme = &kThemes[gTheme - 1];
    if(editor != NULL)
        RGBBackColor(&theme->page);
    if(editor != NULL) {
        Rect view = EditorBounds(window);
        short contentLeft = SidebarShown(window) ? kSidebarWidth + 1 : 0;
        short contentBottom = canvas.bottom - (gFocusMode ? 0 : 23);
        short contentRight = SplitPreview(window) ? view.right : canvas.right;
        EraseMargins((Rect){canvas.top, contentLeft, contentBottom, contentRight}, view);

        if(NeedsPaint(&view, region))
            EditorDraw(editor, region);
        Rect sidebar = {0, 0, contentBottom, contentLeft};
        Rect footer = {contentBottom, 0, canvas.bottom, canvas.right};
        Boolean drawSidebar = contentLeft != 0 && NeedsPaint(&sidebar, region);
        Boolean drawFooter = !gFocusMode && NeedsPaint(&footer, region);
        if(drawSidebar || drawFooter) {
            Str255 counter = {0}, language = {0};
            if(drawFooter) {
                FooterCounter(editor, counter);
                FooterLanguage(editor, language);
            }
            WorkspaceDraw(EditorWorkspace(editor), window, theme, counter, language,
                          drawSidebar, drawFooter);
        }
        Rect outline = OutlineBounds(view);
        if(!EmptyRect(&outline) && NeedsPaint(&outline, region) && EditorOutlineReady(editor))
            DrawOutline(editor, outline, theme);
        RGBBackColor(&theme->page);
        RGBForeColor(&theme->divider);
    } else if(preview == NULL)
        EraseRect(&canvas);
    if(!gFocusMode && preview != NULL && preview->window == window)
        DrawPreview(preview, theme, region);
    if(editor != NULL || preview != NULL) {
        RGBForeColor(&theme->divider);
        short right = canvas.right, bottom = canvas.bottom;
#if TARGET_API_MAC_CARBON
        Pattern gray;
        PenPat(GetQDGlobalsGray(&gray));
#else
        PenPat(&qd.gray);
#endif
        for(short offset = 5; offset <= 13; offset += 4) {
            MoveTo(right - offset, bottom - 2);
            LineTo(right - 2, bottom - offset);
        }
        PenNormal();
    }
    if(editor != NULL)
        RGBForeColor(&theme->text);
    Rect bounds = gQuickOpen.visible && gQuickOpen.window == window
        ? QuickOpenBounds(window) : (Rect){0};
    if(editor != NULL && !EmptyRect(&bounds) && NeedsPaint(&bounds, region)) {
        DrawPanel(bounds, theme);
        Rect field = {bounds.top + 4, bounds.left + kPanelInset,
                      bounds.top + kQuickFieldHeight - 4, bounds.right - kPanelInset};
        DrawPanelField(field, &gQuickOpen.query, "\pQuick Open",
                       gQuickOpen.query.length, true, false, theme);
        for(unsigned i = 0; i < (gQuickOpen.count == 0 ? 1 : gQuickOpen.count); ++i) {
            Rect row = {bounds.top + kQuickFieldHeight + i * kQuickRowHeight,
                        bounds.left + 1,
                        bounds.top + kQuickFieldHeight + (i + 1) * kQuickRowHeight,
                        bounds.right - 1};
            if(gQuickOpen.count != 0 && i == gQuickOpen.selected) {
                RGBForeColor(&theme->text);
                PaintRect(&row);
                RGBBackColor(&theme->text);
                RGBForeColor(&theme->page);
            } else {
                RGBBackColor(&theme->panel);
                RGBForeColor(&theme->text);
            }
            static const Str63 prompt = "\pType a file name";
            static const Str63 searching = "\pSearching...";
            static const Str63 noMatches = "\pNo matching files";
            ConstStr255Param name = gQuickOpen.count != 0 ? gQuickOpen.files[i].name :
                gQuickOpen.query.length == 0 ? prompt : gQuickOpen.searching ? searching : noMatches;
            Str255 label;
            memcpy(label, name, name[0] + 1);
#if !TARGET_API_MAC_CARBON
            short filenameFont = gQuickOpen.count != 0 ? gQuickOpen.filenameFonts[i] : 0;
            TextFont(filenameFont > 0 ? filenameFont : 0);
#endif
            TruncString(bounds.right - bounds.left - 18, label, smTruncMiddle);
            MoveTo(bounds.left + 9, row.top + 13);
            DrawString(label);
        }
        RGBBackColor(&theme->page);
        RGBForeColor(&theme->text);
        TextMode(srcOr);
    }
    if(editor != NULL && gFind.window == window) {
        Rect find = FindBounds(window);
        if(NeedsPaint(&find, region))
            DrawFind(window, theme);
    }
    EndUpdate(window);
#if TARGET_API_MAC_CARBON
    QDFlushPortBuffer(GetWindowPort(window), NULL);
#endif
}

static void RelayoutDocument(WindowRef window)
{
    SetPortWindowPort(window);
    Editor *editor = GetDocument(window);
    if(editor != NULL) {
        LayoutEditor(window);
        WorkspaceRefreshSidebar(EditorWorkspace(editor), window);
    } else {
        PreviewView *preview = FindPreview(window);
        if(preview != NULL) {
            Rect bounds = PreviewBounds(window, false);
            if(preview->html != NULL)
                HTMLPreviewResize(preview->html, &bounds);
            else
                EditorResize(preview->reader, &bounds, NULL);
        }
    }
    InvalidateWindow(window);
}

static void SizeDocument(WindowRef window, short width, short height)
{
    SizeWindow(window, width, height, true);
    RelayoutDocument(window);
}

static OSStatus ZoomDocument(WindowRef window, short part)
{
#if TARGET_API_MAC_CARBON
    (void)part;
    Rect current, target;
    OSStatus status = GetWindowBounds(window, kWindowContentRgn, &current);
    if(status != noErr)
        return status;
    Boolean restore = GetWindowProperty(window, 'Lnwr', 'zoom', sizeof(target),
                                        NULL, &target) == noErr;
    if(!restore) {
        Rect screen = MainScreenBounds();
        GetWindowGreatestAreaDevice(window, kWindowStructureRgn, NULL, &screen);
        Point ideal = {screen.bottom - screen.top, screen.right - screen.left};
        IsWindowInStandardState(window, &ideal, &target);
        status = SetWindowProperty(window, 'Lnwr', 'zoom', sizeof(current), &current);
        if(status != noErr)
            return status;
    }
    status = SetWindowBounds(window, kWindowContentRgn, &target);
    if((restore && status == noErr) || (!restore && status != noErr))
        RemoveWindowProperty(window, 'Lnwr', 'zoom');
    if(status != noErr)
        return status;
#else
    ZoomWindow(window, part, true);
#endif
    RelayoutDocument(window);
    DrawDocument(window);
    return noErr;
}

static void ActivateDocument(WindowRef window, Boolean active)
{
    Editor *editor = GetDocument(window);
    if(editor == NULL) {
        PreviewView *preview = FindPreview(window);
        if(preview != NULL && preview->html != NULL) {
            SetPortWindowPort(window);
            HTMLPreviewActivate(preview->html, active && !gFocusMode);
        }
        return;
    }
    SetPortWindowPort(window);
    EditorActivate(editor, active && !(gQuickOpen.visible && gQuickOpen.window == window));
    if(active)
        WorkspaceCheckExternal(EditorWorkspace(editor), window, true);
}

static void HandleMouseDown(EventRecord *event)
{
    WindowRef window;
    short part = FindWindow(event->where, &window);
    Editor *editor;

    switch(part) {
        case inMenuBar:
            RefreshDocumentMenus();
            UpdateMenus();
            DoMenuCommand(MenuSelect(event->where));
            break;
        case inGoAway:
            if(TrackGoAway(window, event->where) && CanClose(window))
                CloseDocument(window);
            break;
        case inZoomIn:
        case inZoomOut:
            if((GetDocument(window) != NULL || IsPreviewWindow(window)) &&
               TrackBox(window, event->where, part))
                ZoomDocument(window, part);
            break;
        case inDrag: {
            Rect screen = MainScreenBounds();
            DragWindow(window, event->where, &screen);
            break;
        }
        case inGrow:
            if(GetDocument(window) != NULL || IsPreviewWindow(window)) {
                if(window != FrontWindow())
                    SelectWindow(window);
                Rect screen = MainScreenBounds();
                Rect limits = {330, IsPreviewWindow(window) ? 260 : 400,
                               screen.bottom - screen.top - GetMBarHeight(),
                               screen.right - screen.left};
                unsigned long size = GrowWindow(window, event->where, &limits);
                if(size != 0)
                    SizeDocument(window, (short)(size & 0xffff), (short)(size >> 16));
            }
            break;
        case inContent:
            if(window != FrontWindow()) {
                CloseFind();
                if(gQuickOpen.visible)
                    DismissQuickOpen();
                SelectWindow(window);
            } else {
                editor = GetDocument(window);
                PreviewView *preview = FindPreview(window);
                if(editor == NULL && preview != NULL && preview->reader != NULL && preview->ready) {
                    SetPortWindowPort(window);
                    Point point = event->where;
                    GlobalToLocal(&point);
                    EditorPreviewClick(preview->reader, point);
                }
                if(editor != NULL) {
                    SetPortWindowPort(window);
                    Point point = event->where;
                    FSSpec file;
                    GlobalToLocal(&point);
                    if(gFind.window == window) {
                        Rect bounds = FindBounds(window);
                        if(PtInRect(point, &bounds))
                            ClickFind(bounds, point);
                        else
                            CloseFind();
                        break;
                    }
                    if(gQuickOpen.visible) {
                        Rect bounds = QuickOpenBounds(window);
                        if(gQuickOpen.window == window && PtInRect(point, &bounds)) {
                            if(point.v >= bounds.top + kQuickFieldHeight &&
                               gQuickOpen.count != 0) {
                                unsigned row = (point.v - bounds.top - kQuickFieldHeight) /
                                               kQuickRowHeight;
                                if(row < gQuickOpen.count) {
                                    gQuickOpen.selected = row;
                                    OpenQuickSelection();
                                }
                            }
                        } else {
                            DismissQuickOpen();
                        }
                        break;
                    }
                    Boolean contextual = (event->modifiers & controlKey) != 0;
                    contextual |= IsShowContextualMenuClick(event);
                    if(SidebarShown(window) &&
                       WorkspaceClick(editor, window, point, contextual, &file)) {
                        if(file.name[0] != 0)
                            OpenDocument(window, &file);
                        break;
                    }
                    Rect canvas = WindowCanvas(window);
                    if(!gFocusMode && point.v >= canvas.bottom - 23) {
                        Str255 counter, language;
                        FooterCounter(editor, counter);
                        FooterLanguage(editor, language);
                        Rect picker = WorkspaceLanguageBounds(canvas, counter, language);
                        if(!contextual && PtInRect(point, &picker)) {
                            Point anchor = {picker.top, picker.left};
                            LocalToGlobal(&anchor);
                            ChooseSpellingLanguage(editor, window, anchor);
                        } else if(!contextual && counter[0] != 0 &&
                                  point.h >= (EmptyRect(&picker) ? canvas.right - 149 : picker.right) &&
                                  point.h < canvas.right - 18) {
                            short next = gSettings.counter == kCounterWords
                                ? kCounterCharacters : kCounterWords;
                            DoMenuCommand(((long)kViewMenu << 16) | (kFirstCounterItem + next));
                        }
                        break;
                    }
                    Rect view = EditorBounds(window);
                    if(SplitPreview(window) && point.h >= view.right) {
                        Rect divider = PreviewDividerHitBounds(window);
                        if(!contextual && PtInRect(point, &divider))
                            TrackPreviewDivider(window, point, event->when);
                        else if(preview->ready)
                            EditorPreviewClick(preview->reader, point);
                        break;
                    }
                    Rect outline = OutlineBounds(view);
                    if(PtInRect(point, &outline)) {
                        ClickOutline(editor, outline, point);
                        break;
                    }
                    if(contextual) {
                        if(EditorContextMenu(editor, point, &gFindText))
                            ShowFind(window, false);
                        InvalidateFooter(window);
                    } else if(!TrackSelectedText(window, event)) {
                        EditorClick(editor, event);
                    }
                }
            }
            break;
#if !TARGET_API_MAC_CARBON
        case inSysWindow:
            SystemClick(event, window);
            break;
#endif
    }
}

static Boolean gForeground = true;

static void UpdatePreviewCursor(void)
{
    static Boolean resizeCursor;
    if(!gForeground) {
        resizeCursor = false;
        return;
    }
    Boolean overDivider = false;
    WindowRef window = FrontWindow();
    if(SplitPreview(window) && !IsWindowCollapsed(window) &&
       !gQuickOpen.visible && gFind.window != window) {
        GrafPtr saved;
        GetPort(&saved);
        SetPortWindowPort(window);
        Point point;
        GetMouse(&point);
        Rect hit = PreviewDividerHitBounds(window);
        overDivider = PtInRect(point, &hit);
        SetPort(saved);
    }
    if(overDivider && !resizeCursor)
        resizeCursor = SetThemeCursor(kThemeResizeLeftRightCursor) == noErr;
    else if(!overDivider && resizeCursor) {
        InitCursor();
        resizeCursor = false;
    }
}

#if !TARGET_API_MAC_CARBON
enum { kMaxWheelDevices = 8 };
static ISpElementReference gWheels[kMaxWheelDevices];
static UInt32 gWheelCount;
static Boolean gWheelStarted;

static void StartWheelInput(void)
{
    gWheelStarted = ISpStartup() == noErr;
    if(!gWheelStarted)
        return;

    ISpDeviceReference mice[kMaxWheelDevices];
    UInt32 count;
    if(ISpDevices_ExtractByClass(kISpDeviceClass_Mouse, kMaxWheelDevices, &count, mice) != noErr)
        return;

    for(UInt32 i = 0; i < count; ++i) {
        ISpElementListReference elements;
        ISpElementReference wheel;
        UInt32 found;
        if(ISpDevice_GetElementList(mice[i], &elements) == noErr &&
           ISpElementList_ExtractByLabel(elements, kISpElementLabel_Delta_Z, 1, &found, &wheel) == noErr &&
           found != 0 && ISpDevices_Activate(1, &mice[i]) == noErr)
            gWheels[gWheelCount++] = wheel;
    }
}
#endif

static void ScrollWheelAt(WindowRef window, Point mouse, short steps)
{
    PreviewView *preview = FindPreview(window);
    if(!gFocusMode && preview != NULL && preview->window == window) {
        Boolean split = window == preview->owner;
        Rect bounds = PreviewBounds(window, split);
        if(PtInRect(mouse, &bounds)) {
            if(preview->reader != NULL && preview->ready)
                EditorScrollLines(preview->reader, -steps * 3);
            return;
        }
    }
    Editor *editor = GetDocument(window);
    if(editor == NULL)
        return;
    Rect view = EditorBounds(window);
    Rect outline = OutlineBounds(view);
    if(steps != 0 && PtInRect(mouse, &outline)) {
        EditorOutlinePage(editor, OutlineRows(outline), -steps);
        InvalidateRect(&outline);
        return;
    }
    /* Wheel-down is negative. Document rows grow down. */
    if(PtInRect(mouse, &view))
        EditorScrollLines(editor, -steps * 3);
}

#if TARGET_API_MAC_CARBON
static pascal OSStatus CarbonWheel(EventHandlerCallRef next, EventRef event, void *data)
{
    (void)next;
    (void)data;
    EventMouseWheelAxis axis;
    SInt32 delta;
    WindowRef window = FrontWindow();
    if(!gForeground || (GetDocument(window) == NULL && !IsPreviewWindow(window)) ||
       GetEventParameter(event, kEventParamMouseWheelAxis, typeMouseWheelAxis,
                         NULL, sizeof(axis), NULL, &axis) != noErr ||
       axis != kEventMouseWheelAxisY ||
       GetEventParameter(event, kEventParamMouseWheelDelta, typeLongInteger,
                         NULL, sizeof(delta), NULL, &delta) != noErr)
        return eventNotHandledErr;
    SetPortWindowPort(window);
    Point mouse;
    GetMouse(&mouse);
    ScrollWheelAt(window, mouse, delta < -4 ? -4 : delta > 4 ? 4 : delta);
    return noErr;
}

static void StartWheelInput(void)
{
    EventTypeSpec wheel = {kEventClassMouse, kEventMouseWheelMoved};
    InstallApplicationEventHandler(NewEventHandlerUPP(CarbonWheel), 1, &wheel, NULL, NULL);
}
#else
static void PollWheelInput(void)
{
    if(gWheelCount == 0)
        return;

    ISpTickle();
    short steps = 0;
    for(UInt32 i = 0; i < gWheelCount; ++i) {
        ISpElementEvent event;
        Boolean pending;
        while(ISpElement_GetNextEvent(gWheels[i], sizeof(event), &event, &pending) == noErr && pending) {
            SInt32 delta = (SInt32)event.data;
            if(delta > 0 && steps < 4)
                ++steps;
            else if(delta < 0 && steps > -4)
                --steps;
        }
    }
    if(steps == 0 || !gForeground)
        return;

    WindowRef window = FrontWindow();
    if(window == NULL)
        return;

    SetPortWindowPort(window);
    Point mouse;
    GetMouse(&mouse);
    ScrollWheelAt(window, mouse, steps);
}
#endif

static long CommandMenuSelection(const EventRecord *event)
{
    unsigned char key = event->message & charCodeMask;
    if(GetDocument(FrontWindow()) != NULL && (event->modifiers & (optionKey | controlKey)) == 0) {
        if(key == ':')
            return ((long)kSpellingMenu << 16) | kReviewSpelling;
        if(key == ';')
            return ((long)kSpellingMenu << 16) |
                   ((event->modifiers & shiftKey) ? kReviewSpelling : kCheckSpelling);
    }
    if((event->modifiers & (shiftKey | optionKey | controlKey)) == shiftKey &&
       GetDocument(FrontWindow()) != NULL) {
        switch(key) {
            case 'S': case 's': return ((long)kFileMenu << 16) | kSaveAsItem;
            case 'G': case 'g': return ((long)kEditMenu << 16) | kFindPreviousItem;
            case 'Z': case 'z': return ((long)kEditMenu << 16) | kRedoItem;
        }
    }
    return MenuKey(key);
}

static void HandleKeyDown(EventRecord *event)
{
    if(FindKey(event))
        return;
    WindowRef window;
    Editor *editor;
    char key = event->message & charCodeMask;

    window = FrontWindow();
    if(gQuickOpen.visible && gQuickOpen.window == window &&
       (event->modifiers & cmdKey) == 0) {
        SetPortWindowPort(window);
        unsigned char input = event->message & charCodeMask;
        if(input == 0x1b) {
            DismissQuickOpen();
        } else if(input == '\r' || input == 3) {
            OpenQuickSelection();
        } else if(input == 0x1e && gQuickOpen.selected > 0) {
            --gQuickOpen.selected;
            InvalidateWindow(window);
        } else if(input == 0x1f && gQuickOpen.selected + 1 < gQuickOpen.count) {
            ++gQuickOpen.selected;
            InvalidateWindow(window);
        } else if(input == 8 && gQuickOpen.query.length != 0) {
            gQuickOpen.query.length = FieldPrevious(&gQuickOpen.query, gQuickOpen.query.length);
            RefreshQuickOpen();
        } else if(input >= 32 && input != 127 && gQuickOpen.query.length < 63) {
            UniChar ch;
            if(EditorDecodeKey(input, &ch))
                gQuickOpen.query.text[gQuickOpen.query.length++] = ch;
            RefreshQuickOpen();
        }
        return;
    }

    Boolean command = (event->modifiers & cmdKey) != 0;
    if(command) {
        Boolean navigation = key >= 0x1c && key <= 0x1f &&
                             (event->modifiers & (optionKey | controlKey)) == 0;
        if(navigation) {
            if(gQuickOpen.visible)
                DismissQuickOpen();
            window = FrontWindow();
            editor = GetDocument(window);
            if(editor != NULL) {
                SetPortWindowPort(window);
                EditorKey(editor, event);
            }
        } else {
            UpdateMenus();
            DoMenuCommand(CommandMenuSelection(event));
        }
        return;
    }

    editor = GetDocument(window);
    if(editor != NULL) {
        SetPortWindowPort(window);
        EditorKey(editor, event);
    } else {
        PreviewView *preview = FindPreview(window);
        if(preview != NULL && preview->reader != NULL && preview->ready) {
            SetPortWindowPort(window);
            EditorPreviewKey(preview->reader, (unsigned char)key);
        }
    }
}

static Boolean InsertUnicodeInput(const UniChar *text, unsigned length, unsigned modifiers)
{
    WindowRef window = FrontWindow();
    Editor *editor = GetDocument(window);
    if(editor == NULL || length == 0 || (modifiers & (cmdKey | controlKey)))
        return false;
    for(unsigned i = 0; i < length; ++i) {
        UniChar ch = text[i];
        if(ch < ' ' || ch == 0x7f || (ch >= 0xf700 && ch <= 0xf747))
            return false;
        if((ch & 0xfc00) == 0xd800) {
            if(++i == length || (text[i] & 0xfc00) != 0xdc00)
                return false;
        } else if((ch & 0xfc00) == 0xdc00) {
            return false;
        }
    }
    SetPortWindowPort(window);
    if(gFind.window == window) {
        EditFindText(gFind.replaceField ? &gReplaceText : &gFindText, text, length, 0);
    } else if(gQuickOpen.visible && gQuickOpen.window == window) {
        SearchField *field = &gQuickOpen.query;
        if(length <= 63 - field->length) {
            memcpy(field->text + field->length, text, length * sizeof(*text));
            field->length += length;
            RefreshQuickOpen();
        }
    } else {
        EditorInsertText(editor, text, length);
    }
    return true;
}

#if TARGET_API_MAC_CARBON
static pascal OSStatus UnicodeInput(EventHandlerCallRef next, EventRef event, void *data)
{
    (void)next;
    (void)data;
    EventRef key;
    UInt32 modifiers = 0, size;
    if(GetEventParameter(event, kEventParamTextInputSendKeyboardEvent, typeEventRef,
                         NULL, sizeof(key), NULL, &key) == noErr)
        GetEventParameter(key, kEventParamKeyModifiers, typeUInt32, NULL, sizeof(modifiers), NULL, &modifiers);
    if(GetEventParameter(event, kEventParamTextInputSendText, typeUnicodeText, NULL, 0, &size, NULL) != noErr ||
       size == 0 || size % sizeof(UniChar) != 0 || size > 2 * kDocumentTextLimit)
        return eventNotHandledErr;
    UniChar *text = malloc(size);
    if(text == NULL)
        return memFullErr;
    OSStatus error = GetEventParameter(event, kEventParamTextInputSendText, typeUnicodeText,
                                       NULL, size, NULL, text);
    Boolean inserted = error == noErr && InsertUnicodeInput(text, size / sizeof(*text), modifiers);
    free(text);
    return inserted ? noErr : eventNotHandledErr;
}
#else
static pascal OSErr UnicodeInput(const AppleEvent *event, AppleEvent *reply, long refcon)
{
    (void)reply;
    (void)refcon;
    EventRecord key;
    DescType type;
    Size size;
    Boolean hasKey = AEGetParamPtr(event, keyAETSMEventRecord, typeLowLevelEventRecord,
                                   &type, &key, sizeof(key), &size) == noErr && size == sizeof(key);
    AEDesc text;
    if(AEGetParamDesc(event, keyAETheData, typeUnicodeText, &text) == noErr) {
        size = GetHandleSize(text.dataHandle);
        HLock(text.dataHandle);
        Boolean inserted = size % sizeof(UniChar) == 0 &&
            InsertUnicodeInput((const UniChar *)*text.dataHandle, size / sizeof(UniChar),
                               hasKey ? key.modifiers : 0);
        AEDisposeDesc(&text);
        if(inserted)
            return noErr;
    }
    if(hasKey)
        HandleKeyDown(&key);
    return noErr;
}
#endif

static void DispatchEvent(EventRecord *event)
{
    enum { kSuspendResumeMessage = 1, kResumeFlag = 1 };
    WindowRef window;

    PreviewView *preview = FindPreview(FrontWindow());
    if(!gFocusMode && preview != NULL && preview->html != NULL && preview->ready) {
        Boolean content = event->what == mouseDown &&
                          FindWindow(event->where, &window) == inContent && window == preview->window;
        Boolean key = (event->what == keyDown || event->what == autoKey) &&
                      !(event->modifiers & cmdKey);
        if((content || key) && HTMLPreviewEvent(preview->html, event))
            return;
    }

    switch(event->what) {
        case mouseDown: HandleMouseDown(event); break;
        case keyDown:
        case autoKey:
#if !TARGET_API_MAC_CARBON
            if(gTextInput != NULL && !(event->modifiers & (cmdKey | controlKey)) && TSMEvent(event))
                break;
#endif
            HandleKeyDown(event);
            break;
        case updateEvt: DrawDocument((WindowRef)event->message); break;
        case activateEvt:
            window = (WindowRef)event->message;
            ActivateDocument(window, (event->modifiers & activeFlag) != 0);
            break;
        case osEvt:
            if((event->message >> 24) == kSuspendResumeMessage) {
                Boolean foreground = (event->message & kResumeFlag) != 0;
                gForeground = foreground;
                if(gTextInput != NULL) {
                    if(foreground)
                        ActivateTSMDocument(gTextInput);
                    else
                        DeactivateTSMDocument(gTextInput);
                }
                ActivateDocument(FrontWindow(), foreground);
            }
            break;
        case kHighLevelEvent: AEProcessAppleEvent(event); break;
    }
}

static pascal OSErr OpenDocuments(const AppleEvent *event, AppleEvent *reply, long refcon)
{
    CloseFind();
    (void)reply;
    (void)refcon;
    AEDescList documents;
    OSErr error = AEGetParamDesc(event, keyDirectObject, typeAEList, &documents);
    if(error != noErr)
        return error;
    long count = 0;
    error = AECountItems(&documents, &count);
    for(long i = 1; error == noErr && i <= count; ++i) {
        FSSpec file;
        AEKeyword keyword;
        DescType type;
        Size size;
        error = AEGetNthPtr(&documents, i, typeFSS, &keyword, &type,
                            &file, sizeof(file), &size);
        if(error == noErr) {
            WindowRef window = i == 1 ? FrontWindow() : NULL;
            Editor *editor = GetDocument(window);
            if(editor == NULL || WorkspaceIsRecovered(EditorWorkspace(editor)))
                window = NULL;
            OSErr openError = OpenDocument(window, &file);
            if(openError != userCanceledErr)
                error = openError;
        }
    }
    AEDisposeDesc(&documents);
    return error;
}

#if TARGET_API_MAC_CARBON
static pascal OSErr QuitApplication(const AppleEvent *event, AppleEvent *reply, long refcon)
{
    (void)event;
    (void)reply;
    (void)refcon;
    DoMenuCommand(((long)kFileMenu << 16) | kQuitItem);
    return gRunning ? userCanceledErr : noErr;
}
#endif

#ifdef LINEWREN_SMOKE_TEST

static char gATSUITiming[256];
static char gQuickOpenTiming[160];

static const char *SmokeEditorInput(WindowRef window, Editor *editor)
{
    static const UniChar lines[] = {'a', 'b', 'c', '\r', 'd', 'e', 'f', '\r', 'g', 'h', 'i', '\r'};
    enum { kRepeats = 12 };
    Handle source = NewHandle(sizeof(lines) * kRepeats);
    if(source == NULL)
        return "FAIL: allocate the editor input fixture";
    for(unsigned i = 0; i < kRepeats; ++i)
        memcpy(*source + i * sizeof(lines), lines, sizeof(lines));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the editor input fixture";
    }

    EventRecord key = {.what = keyDown, .message = 0x1f};
    DispatchEvent(&key);
    key.message = 0x1d;
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 5, 5))
        return "FAIL: place the caret in the middle of the second line";

    key.modifiers = cmdKey | shiftKey;
    key.message = (0x7b << 8) | 0x1c;
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 5, 4))
        return "FAIL: Command-Shift-Left did not select to the start of the line";
    key.message = (0x7c << 8) | 0x1d;
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 5, 7))
        return "FAIL: Command-Shift-Right did not select to the end of the line";
    key.message = (0x7e << 8) | 0x1e;
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 5, 0))
        return "FAIL: Command-Shift-Up did not select to the start of the document";
    key.message = (0x7d << 8) | 0x1f;
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 5, sizeof(lines) * kRepeats / sizeof(UniChar)))
        return "FAIL: Command-Shift-Down did not select to the end of the document";

    key.modifiers = cmdKey;
    key.message = (0x7e << 8) | 0x1e;
    DispatchEvent(&key);
    key.modifiers = shiftKey;
    key.message = (0x7c << 8) | 0x1d;
    DispatchEvent(&key);
    Rect view = EditorBounds(window);
    Point mouse = {view.top + 1, view.left + 1};
    ScrollWheelAt(window, mouse, -1);
    if(EditorTopOffset(editor) != 12 || !EditorSelectionAt(editor, 0, 1))
        return "FAIL: wheel-down did not scroll from the top and preserve the selection";
    ScrollWheelAt(window, mouse, 1);
    if(EditorTopOffset(editor) != 0 || !EditorSelectionAt(editor, 0, 1))
        return "FAIL: wheel-up did not return to the top and preserve the selection";
    mouse.h = view.left - 1;
    ScrollWheelAt(window, mouse, -1);
    if(EditorTopOffset(editor) != 0)
        return "FAIL: wheel input outside the editor scrolled the document";
    mouse.h = view.left + 1;
    ScrollWheelAt(window, mouse, -1);
    unsigned top = EditorTopOffset(editor);
    key.modifiers = cmdKey;
    key.message = 'a';
    DispatchEvent(&key);
    if(top == 0 || EditorTopOffset(editor) != top ||
       !EditorSelectionAt(editor, 0, sizeof(lines) * kRepeats / sizeof(UniChar)))
        return "FAIL: Select All moved the viewport or missed text";
    return NULL;
}

static const char *SmokeTypographyMenus(Editor *editor)
{
    if(gTypography.family != EditorDefaultTypography().family ||
       !EditorTypographyMatches(editor, gTypography))
        return "FAIL: unavailable saved font did not fall back to the default";
    for(short item = 1, count = CountMenuItems(gFontMenu); item <= count; ++item) {
        short mark;
        GetItemMark(gFontMenu, item, &mark);
        if((mark != 0) != (item == gFontItem))
            return "FAIL: the Font menu did not mark exactly the active font";
    }
    EditorTypography initial = gTypography;
    short originalItem = gFontItem;
    short alternate = FindFontItem("\pGeneva");
    if(alternate == 0 || alternate == originalItem)
        alternate = FindFontItem("\pMonaco");
    if(originalItem == 0 || alternate == 0 || alternate == originalItem)
        return "FAIL: installed font families missing from the menu";

    EditorCommand(editor, kSelectAllItem);
    Handle before;
    if(EditorEncodeText(editor, &before) != noErr)
        return "FAIL: could not snapshot the document before switching typography";
    DoMenuCommand(((long)kFontMenu << 16) | alternate);
    DoMenuCommand(((long)kSizeMenu << 16) | SizeItem(24));
    Boolean selected = gFontItem == alternate && gTypography.family != initial.family &&
                       EditorTypographyMatches(editor, gTypography) && gTypography.points == 24;
    short mark;
    GetItemMark(gFontMenu, alternate, &mark);
    selected &= mark != 0;
    GetItemMark(gSizeMenu, SizeItem(24), &mark);
    selected &= mark != 0;

    EventRecord key = {.what = keyDown, .message = '-', .modifiers = cmdKey};
    DispatchEvent(&key);
    selected &= gTypography.points == 20 && EditorTypographyMatches(editor, gTypography);
    key.message = '+';
    DispatchEvent(&key);
    selected &= gTypography.points == 24 && EditorTypographyMatches(editor, gTypography);

    Handle after;
    Boolean sameText = EditorEncodeText(editor, &after) == noErr;
    if(sameText) {
        sameText = GetHandleSize(before) == GetHandleSize(after) &&
                   memcmp(*before, *after, GetHandleSize(before)) == 0;
        DisposeHandle(after);
    }
    DisposeHandle(before);
    Boolean editingState = EditorAllSelected(editor) && EditorCanUndo(editor);
    DoMenuCommand(((long)kFontMenu << 16) | originalItem);
    DoMenuCommand(((long)kSizeMenu << 16) | SizeItem(initial.points));
    if(!selected)
        return "FAIL: font, size, checkmarks, or size shortcuts did not apply";
    if(!sameText || !editingState)
        return "FAIL: switching typography changed the document or editing state";
    return NULL;
}

static Boolean SmokeSourceIs(Editor *editor, const char *expected)
{
    Handle bytes;
    if(EditorEncodeText(editor, &bytes) != noErr)
        return false;
    size_t length = strlen(expected);
    Boolean equal = GetHandleSize(bytes) == length && memcmp(*bytes, expected, length) == 0;
    DisposeHandle(bytes);
    return equal;
}

static const char *SmokePreview(WindowRef original)
{
    WindowRef window = NewDocument(NULL);
    Editor *editor = GetDocument(window);
    if(editor == NULL)
        return "FAIL: create the preview fixture document";
    const UniChar markdown[] = {'#', ' ', 'T', 'i', 't', 'l', 'e', '\r', '\r', '*', 'B', '*'};
    EditorInsertText(editor, markdown, sizeof(markdown) / sizeof(*markdown));
    short family;
    if(EditorMonospaceFamily(&family)) {
        long command = ((long)kViewMenu << 16) | kMonospaceItem;
        DoMenuCommand(command);
        EditorTypography fixed = {family, gTypography.points, gTypography.lineSpacing, true};
        short mark;
        GetItemMark(GetMenu(kViewMenu), kMonospaceItem, &mark);
        Boolean selected = gSettings.monospace && mark != 0 && EditorTypographyMatches(editor, fixed);
        DoMenuCommand(command);
        if(!selected || gSettings.monospace || !EditorTypographyMatches(editor, gTypography) ||
           !SmokeSourceIs(editor, "# Title\n\n*B*") || !EditorCanUndo(editor))
            return "FAIL: monospace did not preserve the source and restore its typeface";
    }

    long splitCommand = ((long)kViewMenu << 16) | kSplitPreviewItem;
    long windowCommand = ((long)kViewMenu << 16) | kWindowPreviewItem;
    EventRecord key = {.what = keyDown, .message = '3', .modifiers = cmdKey};
    Rect wide = EditorBounds(window);
    DispatchEvent(&key);
    PreviewView *preview = FindPreview(window);
    if(preview == NULL || !SplitPreview(window) || !preview->ready ||
       EditorBounds(window).right >= wide.right || !SmokeSourceIs(preview->reader, "Title\n\nB"))
        return "FAIL: Command-3 did not display a rendered split preview";
    DrawDocument(window);

    /* End the fixture's typing group before testing Undo on a single edit. */
    EventRecord end = {.what = keyDown, .message = 0x04};
    EditorKey(editor, &end);
    const UniChar ch = '!';
    EditorInsertText(editor, &ch, 1);
    preview->checkedAt = TickCount() - 12;
    RefreshPreview(preview);
    if(!SmokeSourceIs(preview->reader, "Title\n\nB!"))
        return "FAIL: unsaved edits did not reach the live preview";
    EditorCommand(editor, kUndoItem);
    preview->checkedAt = TickCount() - 12;
    RefreshPreview(preview);
    if(!SmokeSourceIs(preview->reader, "Title\n\nB"))
        return "FAIL: Undo did not refresh the live preview";

    const UniChar comment[] = {'\r', '\r', '<', '!', '-', '-', ' ', '-', '-', '>'};
    unsigned rendered = EditorRevision(preview->reader);
    EditorInsertText(editor, comment, sizeof(comment) / sizeof(*comment));
    preview->checkedAt = TickCount() - 12;
    RefreshPreview(preview);
    if(EditorRevision(preview->reader) != rendered)
        return "FAIL: an HTML comment caused an unchanged preview to repaint";
    EditorCommand(editor, kUndoItem);

    Rect startEditor = EditorBounds(window);
    Rect startPreview = PreviewBounds(window, true);
    if(abs((startEditor.right - startEditor.left) - (startPreview.right - startPreview.left)) > 2)
        return "FAIL: the editor and preview panes did not have equal widths";
    ResizePreviewDivider(window, PreviewDivider(window) - 30);
    Rect resizedEditor = EditorBounds(window);
    Rect resizedPreview = PreviewBounds(window, true);
    if(resizedEditor.right != startEditor.right - 30 || resizedPreview.left != startPreview.left - 30)
        return "FAIL: resizing the divider did not move both pane edges";
    DoMenuCommand(splitCommand);
    DoMenuCommand(splitCommand);
    preview = FindPreview(window);
    if(preview == NULL || EditorBounds(window).right != resizedEditor.right)
        return "FAIL: hiding the preview discarded its split position";
    long focusCommand = ((long)kViewMenu << 16) | kFocusItem;
    DoMenuCommand(focusCommand);
    if(SplitPreview(window) || EditorBounds(window).right != wide.right)
        return "FAIL: Focus Layout did not hide the split preview";
    UpdateMenus();
    EventRecord sidebarKey = {.what = keyDown, .message = '1', .modifiers = cmdKey};
    EventRecord outlineKey = {.what = keyDown, .message = '2', .modifiers = cmdKey};
    if(CommandMenuSelection(&sidebarKey) != 0 || CommandMenuSelection(&outlineKey) != 0)
        return "FAIL: Focus Layout did not disable Sidebar and Outline shortcuts";
    DoMenuCommand(focusCommand);
    if(!SplitPreview(window) || EditorBounds(window).right != resizedEditor.right)
        return "FAIL: leaving Focus Layout did not restore the preview split";
    UpdateMenus();
    if(CommandMenuSelection(&sidebarKey) != (((long)kViewMenu << 16) | kSidebarItem) ||
       CommandMenuSelection(&outlineKey) != (((long)kViewMenu << 16) | kOutlineItem))
        return "FAIL: leaving Focus Layout did not restore Sidebar and Outline shortcuts";
    Point divider = {startPreview.top, PreviewDivider(window)};
    unsigned long clickedAt = TickCount();
    ClickPreviewDivider(window, divider, clickedAt);
    if(EditorBounds(window).right != resizedEditor.right)
        return "FAIL: a single click reset the preview split";
    ClickPreviewDivider(window, divider, clickedAt + 1);
    if(EditorBounds(window).right != startEditor.right ||
       PreviewBounds(window, true).left != startPreview.left)
        return "FAIL: double-clicking the divider did not restore the equal split";

    DoMenuCommand(windowCommand);
    preview = FindPreview(window);
    Rect restored = EditorBounds(window);
    if(preview == NULL || !IsPreviewWindow(FrontWindow()) || preview->window != FrontWindow() ||
       GetDocument(preview->window) != NULL || !EqualRect(&wide, &restored))
        return "FAIL: switching to a separate preview window did not restore the editor width";
    DrawDocument(preview->window);
    key.modifiers = 0;
    key.message = 'q';
    DispatchEvent(&key);
    if(!SmokeSourceIs(preview->reader, "Title\n\nB") || !SmokeSourceIs(editor, "# Title\n\n*B*"))
        return "FAIL: typing in the preview changed the text";
    SetPortWindowPort(window);
    static const UniChar geometry[] =
        u"\r\r- Bullet\r- [ ] Unchecked\r- [x] Checked\r\r> Quote"
        u"\r\r| Item | Notes | Count |\r| --- | :---: | ---: |"
        u"\r| A | The second column has a long description that wraps while the other columns stay aligned. | 12 |"
        u"\r| B | | 3 |";
    EditorInsertText(editor, geometry, sizeof(geometry) / sizeof(*geometry) - 1);
    preview->checkedAt = TickCount() - 12;
    RefreshPreview(preview);
    DrawDocument(preview->window);
    if(!EditorPreviewGeometryMatches(preview->reader))
        return "FAIL: the native preview did not align lists and quotes or lay out the table";
    DoMenuCommand(focusCommand);
    if(IsWindowVisible(preview->window))
        return "FAIL: Focus Layout did not hide the separate preview";
    DoMenuCommand(focusCommand);
    if(!IsWindowVisible(preview->window))
        return "FAIL: leaving Focus Layout did not restore the separate preview";
    SelectDocument(preview->window);
    DoMenuCommand(((long)kFileMenu << 16) | kCloseItem);
    if(FindPreview(window) != NULL || GetDocument(window) != editor)
        return "FAIL: closing the preview closed or changed its source window";

    SelectDocument(window);
    DoMenuCommand(splitCommand);
    DoMenuCommand(windowCommand);
    if(HTMLPreviewAvailable()) {
        DoMenuCommand(((long)kViewMenu << 16) | kHTMLPreviewItem);
        preview = FindPreview(window);
        if(preview == NULL || preview->html == NULL || !preview->ready ||
           preview->window != FrontWindow())
            return "FAIL: Apple's HTML renderer did not load the Markdown preview";
        DrawDocument(preview->window);
    }
    CloseDocument(window);
    if(gPreviews != NULL)
        return "FAIL: closing the editor left its preview open";
    SelectDocument(original);
    return NULL;
}

typedef struct {
    Point destination;
    SInt16 modifiers;
    unsigned samples;
} SmokeDragInput;

static OSErr SmokeDragMouse(Point *mouse, SInt16 *modifiers, void *refcon, DragRef drag)
{
    (void)drag;
    SmokeDragInput *input = refcon;
    *mouse = input->destination;
    *modifiers = input->modifiers | (input->samples++ >= 2 ? btnState : 0);
    return noErr;
}

static OSErr SmokeTrackSelection(WindowRef window, Editor *editor, Point start,
                                 Point destination, SInt16 modifiers)
{
    RgnHandle region = EditorTextDragRegion(editor, start);
    if(region == NULL)
        return dragNotAcceptedErr;
    LocalToGlobal(&start);
    LocalToGlobal(&destination);
    EventRecord event = {.what = mouseDown, .where = start, .when = TickCount(), .modifiers = modifiers};
    DragRef drag;
    OSErr status = NewDrag(&drag);
    if(status != noErr) {
        DisposeRgn(region);
        return status;
    }
    SmokeDragInput input = {.destination = destination, .modifiers = modifiers};
    DragInputUPP inputProc = NewDragInputUPP(SmokeDragMouse);
    status = inputProc != NULL ? SetDragInputProc(drag, inputProc, &input) : memFullErr;
    if(status == noErr)
        status = TrackTextDrag(window, &event, region, drag);
    DisposeDrag(drag);
    if(inputProc != NULL)
        DisposeDragInputUPP(inputProc);
    DisposeRgn(region);
    return status;
}

static const char *SmokeSelectionDrag(WindowRef window, Editor *editor)
{
    static const UniChar source[] = u"one two three";
    Handle text;
    if(PtrToHand(source, &text, sizeof(source) - sizeof(*source)) != noErr)
        return "FAIL: allocate the selection drag fixture";
    if(EditorTakeText(editor, text) != noErr) {
        DisposeHandle(text);
        return "FAIL: load the selection drag fixture";
    }
    unsigned ordinal;
    if(EditorSearch(editor, &(SearchField){u"two ", 4}, 1, &ordinal) != 1 || !EditorSelectionAt(editor, 4, 8))
        return "FAIL: select the drag fixture";
    DrawDocument(window);
    Rect view = EditorBounds(window);
    Point start = {view.top + 6, view.left};
    RgnHandle region = NULL;
    while(start.h < view.right && region == NULL) {
        start.h += 4;
        region = EditorTextDragRegion(editor, start);
    }
    if(region == NULL)
        return "FAIL: selected text did not have a draggable region";
    DisposeRgn(region);
    Point beginning = {view.top + 6, view.left + 1};
    if(SmokeTrackSelection(window, editor, start, beginning, 0) != noErr ||
       !SmokeSourceIs(editor, "two one three") || !EditorSelectionAt(editor, 0, 4))
        return "FAIL: native drag did not move the selected text to the pointer";
    EditorCommand(editor, kUndoItem);
    if(!SmokeSourceIs(editor, "one two three") || !EditorSelectionAt(editor, 4, 8))
        return "FAIL: Undo did not restore the moved selection";
    EditorCommand(editor, kRedoItem);
    if(!SmokeSourceIs(editor, "two one three") || !EditorSelectionAt(editor, 0, 4))
        return "FAIL: Redo did not restore the move";
    EditorCommand(editor, kUndoItem);
    if(EditorDropSelection(editor, start, false) || EditorCanUndo(editor) ||
       !SmokeSourceIs(editor, "one two three") || !EditorSelectionAt(editor, 4, 8))
        return "FAIL: dropping onto the original selection changed the document";
    Point end = {view.bottom - 4, view.left + 1};
    if(SmokeTrackSelection(window, editor, start, end, optionKey) != noErr ||
       !SmokeSourceIs(editor, "one two threetwo ") || !EditorSelectionAt(editor, 13, 17))
        return "FAIL: Option-drag did not copy the selection";
    EditorCommand(editor, kUndoItem);
    if(!SmokeSourceIs(editor, "one two three") || !EditorSelectionAt(editor, 4, 8))
        return "FAIL: Undo did not remove the copied selection";
    if(SmokeTrackSelection(window, editor, start, end, 0) != noErr ||
       !SmokeSourceIs(editor, "one threetwo ") || !EditorSelectionAt(editor, 9, 13))
        return "FAIL: dragging forward did not adjust the drop position";
    return NULL;
}

static const char *SmokeTextDrop(WindowRef window, Editor *editor)
{
    static const UniChar source[] = u"Document";
    static const UniChar unicode[] = u"\u00e9\r\n";
    static const char utf8[] = "\xc3\xa9\n";
    static const char roman[] = "\x8e\r";
    const struct { FlavorType flavor; const void *data; Size size; } cases[] = {
        {'utxt', unicode, sizeof(unicode) - sizeof(*unicode)},
        {'utf8', utf8, sizeof(utf8) - 1},
        {'TEXT', roman, sizeof(roman) - 1}
    };
    Handle text;
    if(PtrToHand(source, &text, sizeof(source) - sizeof(*source)) != noErr)
        return "FAIL: allocate the text drop fixture";
    if(EditorTakeText(editor, text) != noErr) {
        DisposeHandle(text);
        return "FAIL: load the text drop fixture";
    }
    EditorCommand(editor, kSelectAllItem);
    Rect view = EditorBounds(window);
    Point sidebar = {view.top + 1, 10};
    Point start = {view.top + 1, view.left + 1};
    for(unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        DragRef drag;
        if(NewDrag(&drag) != noErr)
            return "FAIL: create the text drag";
        Boolean accepted = AddDragItemFlavor(drag, 1, cases[i].flavor, cases[i].data,
                                             cases[i].size, 0) == noErr &&
                           ProcessDrop(drag, window, NULL) == kDropText &&
                           ProcessDrop(drag, window, &sidebar) == 0 &&
                           ProcessDrop(drag, window, &start) == kDropText;
        DisposeDrag(drag);
        if(!accepted || !SmokeSourceIs(editor, "\xc3\xa9\nDocument") ||
           !EditorSelectionAt(editor, 2, 2))
            return "FAIL: a text drop did not insert at the pointer";
        EditorCommand(editor, kUndoItem);
        if(!SmokeSourceIs(editor, "Document") || !EditorAllSelected(editor))
            return "FAIL: Undo did not restore text and selection after a drop";
    }
    return NULL;
}

static const char *SmokeFormatting(Editor *editor)
{
    static const UniChar sample[] = u"word";
    static const UniChar underscored[] = u" __word__ ";
    static const struct { char key; const char *source; unsigned prefix; } formats[] = {
        {'b', "**word**", 2}, {'i', "*word*", 1}
    };
    Handle source = NewHandle(sizeof(sample) - sizeof(*sample));
    if(source == NULL)
        return "FAIL: allocate the formatting fixture";
    memcpy(*source, sample, sizeof(sample) - sizeof(*sample));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the formatting fixture";
    }
    EditorCommand(editor, kSelectAllItem);
    EventRecord key = {.what = keyDown, .modifiers = cmdKey};
    for(unsigned i = 0; i < sizeof(formats) / sizeof(*formats); ++i) {
        key.message = formats[i].key;
        DispatchEvent(&key);
        if(!SmokeSourceIs(editor, formats[i].source) ||
           !EditorSelectionAt(editor, formats[i].prefix, formats[i].prefix + 4))
            return "FAIL: format shortcut did not wrap and reselect the Markdown text";
        DispatchEvent(&key);
        if(!SmokeSourceIs(editor, "word") || !EditorAllSelected(editor))
            return "FAIL: format shortcut did not remove the surrounding Markdown";
    }
    key.message = 'z';
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, "*word*") || !EditorSelectionAt(editor, 1, 5))
        return "FAIL: one Undo did not restore the formatting and selection";

    key.message = 'b';
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, "***word***"))
        return "FAIL: bold and italic did not combine";
    key.message = 'i';
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, "**word**"))
        return "FAIL: toggling italic removed the nested bold";

    source = NewHandle(sizeof(underscored) - sizeof(*underscored));
    if(source == NULL)
        return "FAIL: allocate the underscore formatting fixture";
    memcpy(*source, underscored, sizeof(underscored) - sizeof(*underscored));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the underscore formatting fixture";
    }
    EditorCommand(editor, kSelectAllItem);
    key.message = 'b';
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, " word ") || !EditorSelectionAt(editor, 1, 5))
        return "FAIL: format shortcut did not remove the selected underscore pair";

    key.message = 0x1d;
    key.modifiers = 0;
    DispatchEvent(&key);
    key.message = 'i';
    key.modifiers = cmdKey;
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, " word** ") || !EditorSelectionAt(editor, 6, 6))
        return "FAIL: format shortcut did not place the caret inside an empty pair";
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, " word ") || !EditorSelectionAt(editor, 5, 5))
        return "FAIL: format shortcut did not cancel the empty pair";
    return NULL;
}

static const char *SmokeViewModes(Editor *editor, WindowRef window)
{
    Rect initial = EditorBounds(window);
    EventRecord shortcut = {.what = keyDown, .modifiers = cmdKey, .message = '1'};
    DispatchEvent(&shortcut);
    Rect withoutSidebar = EditorBounds(window);
    if(gSidebarVisible || withoutSidebar.left != initial.left - kSidebarWidth ||
       withoutSidebar.bottom != initial.bottom)
        return "FAIL: hiding the sidebar did not expand the writing surface";
    DoMenuCommand(((long)kViewMenu << 16) | kFocusItem);
    Rect focused = EditorBounds(window);
    if(!gFocusMode || focused.left != withoutSidebar.left ||
       focused.bottom != withoutSidebar.bottom + 23)
        return "FAIL: Focus did not hide the footer";
    DoMenuCommand(((long)kViewMenu << 16) | kFocusItem);
    DoMenuCommand(((long)kViewMenu << 16) | kSidebarItem);
    Rect restored = EditorBounds(window);
    if(gFocusMode || !gSidebarVisible || !EqualRect(&initial, &restored) ||
       editor != GetDocument(window))
        return "FAIL: leaving Focus did not restore the original layout";
    if(gSettings.typewriter)
        DoMenuCommand(((long)kViewMenu << 16) | kTypewriterItem);
    DoMenuCommand(((long)kViewMenu << 16) | kLineFocusItem);
    if(gSettings.typewriter || gSettings.focusMode != kEditorFocusLine)
        return "FAIL: Line Focus was coupled to Typewriter Scrolling";
    DoMenuCommand(((long)kViewMenu << 16) | kParagraphFocusItem);
    if(gSettings.typewriter || gSettings.focusMode != kEditorFocusParagraph)
        return "FAIL: Paragraph Focus was not exclusive and independent";
    DoMenuCommand(((long)kViewMenu << 16) | kParagraphFocusItem);
    if(gSettings.focusMode != kEditorFocusNone)
        return "FAIL: the active focus mode could not be disabled";
    Str255 label;
    DoMenuCommand(((long)kViewMenu << 16) | (kFirstCounterItem + kCounterCharacters));
    FooterCounter(editor, label);
    if(!EqualString(label, "\p144 characters", true, true))
        return "FAIL: View did not switch to the character count";
    DoMenuCommand(((long)kViewMenu << 16) | (kFirstCounterItem + kCounterHidden));
    FooterCounter(editor, label);
    if(label[0] != 0)
        return "FAIL: View did not hide the counter";
    DoMenuCommand(((long)kViewMenu << 16) | kFirstCounterItem);
    Rect canvas = WindowCanvas(window);
    EventRecord click = {.what = mouseDown, .where = {canvas.bottom - 10, canvas.right - 30}};
    SetPortWindowPort(window);
    LocalToGlobal(&click.where);
    DispatchEvent(&click);
    if(gSettings.counter != kCounterCharacters)
        return "FAIL: clicking the word count did not switch to characters";
    DispatchEvent(&click);
    if(gSettings.counter != kCounterWords)
        return "FAIL: clicking the character count did not switch to words";
    return NULL;
}

static const char *SmokeMarkdownCommands(Editor *editor)
{
    static const UniChar word[] = u"note";
    Handle source = NewHandle(sizeof(word) - sizeof(*word));
    if(source == NULL)
        return "FAIL: allocate the Markdown command fixture";
    memcpy(*source, word, sizeof(word) - sizeof(*word));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the Markdown command fixture";
    }
    EditorCommand(editor, kSelectAllItem);
    static const char *const expected[] = {"# note", "> note", "- note", "- [ ] note"};
    for(short item = kHeadingItem; item <= kTaskItem; ++item) {
        DoMenuCommand(((long)kEditMenu << 16) | item);
        if(!SmokeSourceIs(editor, expected[item - kHeadingItem]))
            return "FAIL: Markdown block command did not apply its prefix";
        EditorCommand(editor, kUndoItem);
        if(!SmokeSourceIs(editor, "note") || !EditorAllSelected(editor))
            return "FAIL: Undo did not restore the source and selection";
    }
    EventRecord link = {.what = keyDown, .modifiers = cmdKey, .message = 'k'};
    DispatchEvent(&link);
    if(!SmokeSourceIs(editor, "[note]()") || !EditorSelectionAt(editor, 7, 7))
        return "FAIL: Command-K did not insert the link and focus its destination";
    return NULL;
}

static Boolean SmokeColorAt(short x, short y, const RGBColor *expected)
{
    RGBColor pixel;
    GetCPixel(x, y, &pixel);
    return abs(pixel.red - expected->red) < 0x800 &&
           abs(pixel.green - expected->green) < 0x800 &&
           abs(pixel.blue - expected->blue) < 0x800;
}

static const char *SmokeOutline(Editor *editor, WindowRef window)
{
    static const UniChar fixture[] = u"# First\r\rBody\r\r## Second\r";
    Handle source = NewHandle(sizeof(fixture) - sizeof(*fixture));
    if(source == NULL)
        return "FAIL: allocate the outline fixture";
    memcpy(*source, fixture, sizeof(fixture) - sizeof(*fixture));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the outline fixture";
    }
    Rect original = EditorBounds(window);
    Rect hidden = OutlineBounds(original);
    if(!EmptyRect(&hidden) || EditorOutlineCount(editor) != 0)
        return "FAIL: the optional outline was visible by default";

    EventRecord shortcut = {.what = keyDown, .modifiers = cmdKey, .message = '2'};
    DispatchEvent(&shortcut);
    Rect view = EditorBounds(window);
    Rect bounds = OutlineBounds(view);
    if(EmptyRect(&bounds) || !EqualRect(&view, &original) ||
       bounds.left <= view.left || bounds.right != view.right - kEditorScrollbarWidth ||
       EditorOutlineCount(editor) != 2)
        return "FAIL: Command-2 did not place the outline inside the document view";
    Str255 label;
    unsigned level;
    if(!EditorOutlineLabel(editor, 1, label, &level) ||
       !EqualString(label, "\pSecond", true, true) || level != 2)
        return "FAIL: the outline did not show the second heading label";
    if(EditorOutlinePage(editor, 1, 1) != 1 || EditorOutlinePage(editor, 1, -1) != 0)
        return "FAIL: the outline did not page through its headings";
    DrawDocument(window);
    SetPortWindowPort(window);
    RGBColor page, rail;
    GetCPixel(bounds.left - 2, bounds.top + 2, &page);
    GetCPixel(bounds.left, bounds.top + 2, &rail);
    if(page.red != rail.red || page.green != rail.green || page.blue != rail.blue)
        return "FAIL: the outline drew a separate background or divider";
    for(short mode = kLightTheme; mode <= kDarkTheme; ++mode) {
        DoMenuCommand(((long)kViewMenu << 16) | mode);
        InvalidateWindow(window);
        DrawDocument(window);
        const EditorTheme *theme = &kThemes[mode - 1];
        Boolean labelInk = false, caretInk = false;
        short secondRow = bounds.top + kOutlineFirstRow + kOutlineRowHeight;
        for(short y = secondRow; y < secondRow + kOutlineRowHeight && !labelInk; ++y) {
            for(short x = bounds.left + 15; x < bounds.left + 65 && !labelInk; ++x)
                labelInk = SmokeColorAt(x, y, &theme->secondary);
        }
        for(short y = view.top; y < view.top + 2 * kOutlineRowHeight && !caretInk; ++y) {
            caretInk = SmokeColorAt(view.left, y, &theme->caret) &&
                       SmokeColorAt(view.left + 1, y, &theme->caret) &&
                       !SmokeColorAt(view.left + 2, y, &theme->caret);
        }
        if(!labelInk || !caretInk)
            return "FAIL: the theme did not draw the secondary label and two-pixel caret";
    }
    DoMenuCommand(((long)kViewMenu << 16) | kLightTheme);
    EventRecord click = {.what = mouseDown,
                         .where = {bounds.top + kOutlineFirstRow + kOutlineRowHeight + 3,
                                   bounds.left + 16}};
    LocalToGlobal(&click.where);
    DispatchEvent(&click);
    if(!EditorSelectionAt(editor, 18, 18) || EditorOutlineCurrent(editor) != 1)
        return "FAIL: clicking an outline row did not jump to its heading";

    DrawDocument(window);
    EventRecord edit = {.what = keyDown, .message = 'N'};
    DispatchEvent(&edit);
    InvalidateRect(&bounds);
    DrawDocument(window);
    short tick = bounds.top + kOutlineFirstRow + kOutlineRowHeight + 5;
    if(!SmokeColorAt(bounds.left + 4, tick, &kThemes[kLightTheme - 1].text))
        return "FAIL: an edit erased the outline before its headings were ready";
    unsigned long now;
    Delay(12, &now);
    EditorIdle(editor);
    if(!EditorOutlineLabel(editor, 1, label, &level) ||
       !EqualString(label, "\pNSecond", true, true))
        return "FAIL: editing a heading did not refresh the outline";
    DoMenuCommand(((long)kViewMenu << 16) | kFocusItem);
    hidden = OutlineBounds(EditorBounds(window));
    if(!EmptyRect(&hidden) || EditorOutlineCount(editor) != 0 || !gSettings.outlineVisible)
        return "FAIL: Focus did not hide the outline while retaining its preference";
    DoMenuCommand(((long)kViewMenu << 16) | kFocusItem);
    if(EditorOutlineCount(editor) != 2)
        return "FAIL: the outline did not return after leaving Focus";
    DispatchEvent(&shortcut);
    return NULL;
}

static const char *SmokeEditHistory(Editor *editor)
{
    Handle empty = NewHandle(0);
    if(empty == NULL)
        return "FAIL: allocate the edit history fixture";
    if(EditorTakeText(editor, empty) != noErr) {
        DisposeHandle(empty);
        return "FAIL: load the edit history fixture";
    }
    EventRecord key = {.what = keyDown};
    for(const char *p = "abc"; *p; ++p) {
        key.message = *p;
        DispatchEvent(&key);
    }
    key.modifiers = cmdKey;
    key.message = 'z';
    DispatchEvent(&key);
    if(!EditorIsEmpty(editor) || !EditorCanRedo(editor) || EditorCanUndo(editor))
        return "FAIL: typing was not grouped into a single Undo";
    key.modifiers = cmdKey | shiftKey;
    key.message = 'Z';
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, "abc") || !EditorSelectionAt(editor, 3, 3))
        return "FAIL: Shift-Command-Z did not restore the typed text and caret";

    key.modifiers = 0;
    key.message = 'd';
    DispatchEvent(&key);
    key.message = 0x1c;
    DispatchEvent(&key);
    key.message = 'x';
    DispatchEvent(&key);
    EditorCommand(editor, kUndoItem);
    if(!SmokeSourceIs(editor, "abcd") || !EditorSelectionAt(editor, 3, 3))
        return "FAIL: moving the caret did not end the typing group";
    key.message = 'y';
    DispatchEvent(&key);
    if(EditorCanRedo(editor) || !SmokeSourceIs(editor, "abcyd"))
        return "FAIL: a new edit did not invalidate Redo";

    static const UniChar loaded[] = u"Loaded text";
    Handle source = NewHandle(sizeof(loaded) - sizeof(*loaded));
    if(source == NULL)
        return "FAIL: allocate the first-edit fixture";
    memcpy(*source, loaded, sizeof(loaded) - sizeof(*loaded));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the first-edit fixture";
    }
    key.message = 'a';
    DispatchEvent(&key);
    if(!SmokeSourceIs(editor, "aLoaded text") || !EditorSelectionAt(editor, 1, 1))
        return "FAIL: the first typed character did not grow the loaded document";
    EditorCommand(editor, kUndoItem);
    if(!SmokeSourceIs(editor, "Loaded text"))
        return "FAIL: undo did not restore the loaded document";
    return NULL;
}

static const char *SmokeFind(Editor *editor, WindowRef window)
{
    static const UniChar fixture[] = u"One two one";
    Handle source = NewHandle(sizeof(fixture) - sizeof(*fixture));
    if(source == NULL)
        return "FAIL: allocate the Find panel fixture";
    memcpy(*source, fixture, sizeof(fixture) - sizeof(*fixture));
    if(EditorTakeText(editor, source) != noErr) {
        DisposeHandle(source);
        return "FAIL: load the Find panel fixture";
    }
    Rect original = EditorBounds(window);
    EventRecord selectWord = {.what = keyDown, .modifiers = optionKey | shiftKey, .message = 0x1d};
    DispatchEvent(&selectWord);
    EventRecord key = {.what = keyDown, .modifiers = cmdKey, .message = 'f'};
    DispatchEvent(&key);
    if(gFind.window != window || gFind.expanded ||
       (gFindText.length != 3 || memcmp(gFindText.text, u"One", 3 * sizeof(UniChar)) != 0))
        return "FAIL: Command-F did not open the Find panel";
    Rect view = EditorBounds(window);
    Rect overlay = FindBounds(window);
    if(!EqualRect(&original, &view) || overlay.top < view.top || overlay.top >= view.bottom)
        return "FAIL: Find did not float over the original document view";
    key.modifiers = 0;
    for(const char *p = "one"; *p; ++p) {
        key.message = *p;
        DispatchEvent(&key);
    }
    DrawDocument(window);
    if(gFind.count != 2 || gFind.ordinal != 1 || !EditorSelectionAt(editor, 0, 3))
        return "FAIL: Find panel did not select and count live matches";
    key.message = '\r';
    DispatchEvent(&key);
    if(gFind.ordinal != 2 || !EditorSelectionAt(editor, 8, 11))
        return "FAIL: Return did not advance the Find match";
    DispatchEvent(&key);
    if(gFind.ordinal != 1)
        return "FAIL: Find did not wrap";
    key.modifiers = shiftKey;
    DispatchEvent(&key);
    if(gFind.ordinal != 2)
        return "FAIL: Shift-Return did not find the previous match";
    CloseFind();
    key.modifiers = cmdKey | shiftKey;
    key.message = 'g';
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 0, 3))
        return "FAIL: Command-Shift-G did not find the previous match with Find closed";
    ShowFind(window, false);
    RunFind(window, 1);

    Rect bounds = FindBounds(window);
    EventRecord click = {.what = mouseDown, .where = {bounds.top + 10, bounds.left + 8}};
    SetPortWindowPort(window);
    LocalToGlobal(&click.where);
    DispatchEvent(&click);
    if(!gFind.expanded || !gFind.replaceField)
        return "FAIL: Find disclosure did not open the Replace field";
    view = EditorBounds(window);
    if(!EqualRect(&original, &view))
        return "FAIL: the Replace row resized the document view";
    key.modifiers = 0;
    key.message = 'x';
    DispatchEvent(&key);
    key.message = '\r';
    DispatchEvent(&key);
    if(gFind.count != 1 || !SmokeSourceIs(editor, "One two x"))
        return "FAIL: Replace did not update the document and match count";
    key.message = 0x1b;
    DispatchEvent(&key);
    Rect restored = EditorBounds(window);
    if(gFind.window != NULL || !EqualRect(&original, &restored))
        return "FAIL: Escape did not restore the document view";
    EditorCommand(editor, kSelectAllItem);
    static const UniChar typed[] = u"École\r\u041f\u0440\u0438\u0432\u0435\u0442";
    if(!InsertUnicodeInput(typed, 5, 0))
        return "FAIL: insert accented Unicode text";
    key.message = '\r';
    DispatchEvent(&key);
    if(!InsertUnicodeInput(typed + 6, 6, 0))
        return "FAIL: insert Cyrillic Unicode text";
    key.message = 0x1e;
    key.modifiers = optionKey | shiftKey;
    DispatchEvent(&key);
    if(!EditorSelectionAt(editor, 12, 6))
        return "FAIL: Option-Shift-Up did not select to the paragraph start";
    ShowFind(window, false);
    if(!InsertUnicodeInput(u"école", 5, 0) || gFind.count != 1 ||
       !EditorSelectionAt(editor, 0, 5))
        return "FAIL: Find did not match Unicode case";
    ShowFind(window, true);
    if(!InsertUnicodeInput(u"\u03a9", 1, 0))
        return "FAIL: enter a Unicode replacement";
    ReplaceFound(false);
    CloseFind();
    if(!SmokeSourceIs(editor, "\xce\xa9\n\xd0\x9f\xd1\x80\xd0\xb8\xd0\xb2\xd0\xb5\xd1\x82"))
        return "FAIL: Replace did not insert Unicode text";
    return NULL;
}

static void SmokeQuickQuery(const char *query)
{
    EventRecord key = {.what = keyDown, .modifiers = cmdKey, .message = 'p'};
    DispatchEvent(&key);
    key.modifiers = 0;
    while(*query != '\0') {
        key.message = (unsigned char)*query++;
        DispatchEvent(&key);
    }
    while(gQuickOpen.searching)
        AdvanceQuickOpen();
}

static const char *SmokeQuickOpenPanel(WindowRef window)
{
    SmokeQuickQuery("");
    if(!gQuickOpen.visible || gQuickOpen.window != window || gQuickOpen.query.length != 0)
        return "FAIL: Quick Open palette did not appear";
    DrawDocument(window);
    Rect bounds = QuickOpenBounds(window);
    RGBColor pixel;
    GetCPixel(bounds.right - 10, bounds.top + 8, &pixel);
    if(pixel.red < 0xaaaa)
        return "FAIL: Quick Open prompt background was painted with the text color";
    EventRecord key = {.what = keyDown, .message = 'n'};
    DispatchEvent(&key);
    if(!gQuickOpen.visible || gQuickOpen.query.length != 1 || gQuickOpen.query.text[0] != 'n')
        return "FAIL: Quick Open palette did not accept a query";
    key.message = 8;
    DispatchEvent(&key);
    if(gQuickOpen.query.length != 0)
        return "FAIL: Quick Open palette did not erase its query";
    key.message = 0x1b;
    DispatchEvent(&key);
    if(gQuickOpen.visible)
        return "FAIL: Quick Open palette did not dismiss with Escape";
    return NULL;
}

static void QuickOpenFixtureName(FSSpec *file, unsigned index)
{
    file->name[0] = snprintf((char *)file->name + 1, sizeof(file->name) - 1,
                             "Search-%04u.txt", index);
}

static const char *SmokeQuickOpenLarge(WindowRef window)
{
    enum { kFixtureFiles = 2048 };
    FSSpec folder;
    if(HGetVol(NULL, &folder.vRefNum, &folder.parID) != noErr)
        return "FAIL: locate the Quick Open fixture folder";
    folder.name[0] = snprintf((char *)folder.name + 1, sizeof(folder.name) - 1,
                              "Linewren-search-%08lx", TickCount());
    FSSpec file = {.vRefNum = folder.vRefNum};
    if(FSpDirCreate(&folder, smSystemScript, &file.parID) != noErr)
        return "FAIL: create the Quick Open fixture folder";

    unsigned created = 0;
    const char *result = "FAIL: populate the Quick Open fixture";
    for(; created < kFixtureFiles; ++created) {
        QuickOpenFixtureName(&file, created);
        if(FSpCreate(&file, 'Lnwr', 'TEXT', smSystemScript) != noErr)
            goto done;
    }
    Workspace *workspace = EditorWorkspace(GetDocument(window));
    result = "FAIL: attach the large Quick Open fixture";
    if(WorkspaceAttachFolder(workspace, window, file.vRefNum, file.parID) != noErr)
        goto done;
    SmokeQuickQuery("");
    EventRecord key = {.what = keyDown, .message = 'z'};
    unsigned long started = TickCount();
    DispatchEvent(&key);
    unsigned long keyTicks = TickCount() - started;
    result = "FAIL: Quick Open completed a large scan inside a keystroke";
    if(!gQuickOpen.searching || gQuickOpen.count != 0)
        goto done;
    unsigned batches = 0;
    unsigned long longest = keyTicks;
    while(gQuickOpen.searching && batches++ < kFixtureFiles + 2) {
        unsigned long before = TickCount();
        AdvanceQuickOpen();
        unsigned long elapsed = TickCount() - before;
        if(elapsed > longest)
            longest = elapsed;
    }
    snprintf(gQuickOpenTiming, sizeof(gQuickOpenTiming),
             "Quick Open, %u files: no-match key %lu ticks, longest batch %lu ticks, %u background batches",
             kFixtureFiles, keyTicks, longest, batches);
    result = "FAIL: Quick Open did not finish reporting no matches";
    if(gQuickOpen.searching || gQuickOpen.count != 0)
        goto done;

    key.message = 'z';
    DispatchEvent(&key);
    key.message = 8;
    DispatchEvent(&key);
    DispatchEvent(&key);
    for(const char *query = "2047"; *query != '\0'; ++query) {
        key.message = (unsigned char)*query;
        DispatchEvent(&key);
    }
    for(batches = 0; gQuickOpen.searching && batches < kFixtureFiles + 2; ++batches)
        AdvanceQuickOpen();
    QuickOpenFixtureName(&file, kFixtureFiles - 1);
    result = "FAIL: replacing the query did not find a later match";
    if(gQuickOpen.searching || gQuickOpen.count != 1 ||
       !EqualString(gQuickOpen.files[0].name, file.name, true, true))
        goto done;
    key.message = 8;
    DispatchEvent(&key);
    key.message = 0x1b;
    DispatchEvent(&key);
    result = gQuickOpen.visible || gQuickOpen.searching
        ? "FAIL: Escape did not cancel the catalog scan" : NULL;
done:
    DismissQuickOpen();
    while(created != 0) {
        QuickOpenFixtureName(&file, --created);
        FSpDelete(&file);
    }
    FSpDelete(&folder);
    return result;
}

static const char *SmokeFinderDrop(WindowRef window, const FSSpec *note, const FSSpec *plain)
{
    Workspace *workspace = EditorWorkspace(GetDocument(window));
    DragRef drag;
    if(NewDrag(&drag) != noErr)
        return "FAIL: create a Finder drag";
    HFSFlavor folder = {0}, file = {.fileSpec = *plain};
    Rect view = EditorBounds(window);
    Point document = {view.top + 1, view.left + 1};
    Point sidebar = {view.top + 1, 10};
    FSSpec roots[kSettingsRootLimit];
    unsigned before = WorkspaceCopyFolders(workspace, roots, kSettingsRootLimit);
    Boolean attached = FSMakeFSSpec(note->vRefNum, note->parID, "\p", &folder.fileSpec) == noErr &&
                       AddDragItemFlavor(drag, 1, kDragFlavorTypeHFS, &folder, sizeof(folder), 0) == noErr &&
                       ProcessDrop(drag, window, NULL) == kDropFolder &&
                       ProcessDrop(drag, window, &document) == 0 &&
                       ProcessDrop(drag, window, &sidebar) == kDropFolder &&
                       ProcessDrop(drag, window, &sidebar) == kDropFolder;
    DisposeDrag(drag);
    if(!attached || WorkspaceCopyFolders(workspace, roots, kSettingsRootLimit) != before + 1)
        return "FAIL: dropping a folder did not attach it once, only in the sidebar";
    if(NewDrag(&drag) != noErr)
        return "FAIL: create a file drag";
    Boolean opened = AddDragItemFlavor(drag, 1, kDragFlavorTypeHFS, &file, sizeof(file), 0) == noErr &&
                     AddDragItemFlavor(drag, 1, 'TEXT', "Plain notes.txt", 15, 0) == noErr &&
                     ProcessDrop(drag, window, &document) == kDropFile;
    DisposeDrag(drag);
    WindowRef dropped = FrontWindow();
    if(!opened || dropped == window || GetDocument(dropped) == NULL ||
       !WorkspaceHasFile(EditorWorkspace(GetDocument(dropped)), plain) ||
       !WorkspaceHasFile(workspace, note))
        return "FAIL: dropping a file did not open it in its own window";
    CloseDocument(dropped);
    SelectDocument(window);
    return NULL;
}

static const char *SmokeQuickOpen(WindowRef window, const FSSpec *note, const FSSpec *plain)
{
    Workspace *workspace = EditorWorkspace(GetDocument(window));
    SmokeQuickQuery("Plain notes");
    if(gQuickOpen.count != 1 || !EqualString(gQuickOpen.files[0].name, plain->name, true, true))
        return "FAIL: Quick Open did not filter to the plain-text fixture";
    DrawDocument(window);
    Rect bounds = QuickOpenBounds(window);
    RGBColor pixel;
    Boolean labelVisible = false;
    for(short y = bounds.top + kQuickFieldHeight + 2;
        y < bounds.top + kQuickFieldHeight + 15 && !labelVisible; ++y) {
        for(short x = bounds.left + 9; x < bounds.left + 90 && !labelVisible; ++x) {
            GetCPixel(x, y, &pixel);
            labelVisible = pixel.red > 0xaaaa;
        }
    }
    if(!labelVisible)
        return "FAIL: Quick Open selected filename was invisible";
    EventRecord key = {.what = keyDown, .message = '\r'};
    DispatchEvent(&key);
    if(gQuickOpen.visible || !WorkspaceHasFile(workspace, plain))
        return "FAIL: Return did not open the selected Quick Open file";

    SmokeQuickQuery("First draft");
    if(gQuickOpen.count == 0)
        return "FAIL: Quick Open did not find the Markdown fixture";
    bounds = QuickOpenBounds(window);
    EventRecord click = {.what = mouseDown,
                         .where = {bounds.top + kQuickFieldHeight + 5, bounds.left + 12}};
    LocalToGlobal(&click.where);
    DispatchEvent(&click);
    if(gQuickOpen.visible || !WorkspaceHasFile(workspace, note))
        return "FAIL: clicking a Quick Open result did not open the file";
    RefreshDocumentMenus();
    Str255 label;
    GetMenuItemText(gRecentMenu, 1, label);
    if(gSettings.recentCount != 2 || !EqualString(label, note->name, true, true))
        return "FAIL: Open Recent did not list the files in most-recent order";
    if(!SettingsSmokeRecent(&gSettings))
        return "FAIL: Open Recent did not survive a settings save and reload";
    DoMenuCommand(((long)kRecentMenu << 16) | 1);
    if(FrontWindow() != window || gSettings.recentCount != 2)
        return "FAIL: Open Recent duplicated a document that was already open";
    DoMenuCommand(((long)kRecentMenu << 16) | 2);
    WindowRef recent = FrontWindow();
    if(recent == window || GetDocument(recent) == NULL ||
       !WorkspaceHasFile(EditorWorkspace(GetDocument(recent)), plain) ||
       !EqualString(gSettings.recent[0].name, plain->name, true, true))
        return "FAIL: Open Recent did not reopen the selected file";
    CloseDocument(recent);
    SelectWindow(window);
    DoMenuCommand(((long)kRecentMenu << 16) | (gSettings.recentCount + 2));
    if(gSettings.recentCount != 0)
        return "FAIL: Clear Menu did not clear the recent files";
    return SmokeFinderDrop(window, note, plain);
}

static const char *SmokeDocumentMenus(WindowRef window)
{
    MenuID submenu;
    if(GetMenuItemHierarchicalID(GetMenu(kFileMenu), kOpenRecentItem, &submenu) != noErr ||
       submenu != kRecentMenu)
        return "FAIL: File menu did not attach the Open Recent submenu";
    EventRecord key = {.what = keyDown, .modifiers = cmdKey | shiftKey, .message = 'S'};
    UpdateMenus();
    UInt8 modifiers;
    if(GetMenuItemModifiers(GetMenu(kFileMenu), kSaveAsItem, &modifiers) != noErr ||
       modifiers != kMenuShiftModifier ||
       CommandMenuSelection(&key) != (((long)kFileMenu << 16) | kSaveAsItem))
        return "FAIL: Command-Shift-S did not select Save As";
    key.message = 'G';
    if(GetMenuItemModifiers(GetMenu(kEditMenu), kFindPreviousItem, &modifiers) != noErr ||
       modifiers != kMenuShiftModifier ||
       CommandMenuSelection(&key) != (((long)kEditMenu << 16) | kFindPreviousItem))
        return "FAIL: Command-Shift-G did not select Find Previous";
    HiliteMenu(0);

    WindowRef second = NewDocument(NULL);
    if(second == NULL)
        return "FAIL: create the second Window menu fixture";
    RefreshDocumentMenus();
    short mark;
    GetItemMark(gWindowMenu, kFirstDocumentItem, &mark);
    if(CountMenuItems(gWindowMenu) != kFirstDocumentItem + 1 || mark == 0)
        return "FAIL: Window did not list the two documents and mark the active one";
    DoMenuCommand(((long)kWindowMenu << 16) | (kFirstDocumentItem + 1));
    if(FrontWindow() != window)
        return "FAIL: Window did not select the requested document";
    CloseDocument(second);
    Rect normal = WindowCanvas(window);
    DoMenuCommand(((long)kWindowMenu << 16) | kZoomItem);
    Rect zoomed = WindowCanvas(window);
    DoMenuCommand(((long)kWindowMenu << 16) | kZoomItem);
    Rect restored = WindowCanvas(window);
    if(EqualRect(&normal, &zoomed) || !EqualRect(&normal, &restored))
        return "FAIL: Window Zoom did not enlarge and restore the document";
    return NULL;
}


static const char *SmokeApplication(WindowRef window)
{
    Editor *editor = GetDocument(window);
    if(editor == NULL || FrontWindow() != window)
        return "FAIL: could not open the editor window";

    if(CountMenuItems(GetMenuHandle(kEditMenu)) != kSpellingItem ||
       CountMenuItems(GetMenu(kFileMenu)) != kQuitItem)
        return "FAIL: the File or Edit menu did not load all commands";

    MenuID spelling;
    if(GetMenuItemHierarchicalID(GetMenuHandle(kEditMenu), kSpellingItem, &spelling) != noErr ||
       spelling != kSpellingMenu || CountMenuItems(GetMenuHandle(spelling)) != kLiveSpelling)
        return "FAIL: Edit menu did not load the Spelling submenu";

#if !TARGET_API_MAC_CARBON
    MenuRef languages = NewMenu(140, "\pSpelling Language");
    if(languages == NULL)
        return "FAIL: create the spelling language menu";
    AppendClassicSpellingLanguages(languages);
    Str255 english;
    GetMenuItemText(languages, 1, english);
    Boolean usable = ((**languages).enableFlags & 6) == 6 &&
                     EqualString(english, "\pEnglish (US)", true, true);
    DisposeMenu(languages);
    if(!usable)
        return "FAIL: both spelling languages must be selectable";
#endif

#if TARGET_API_MAC_CARBON
    WindowAttributes attributes;
    if(GetWindowAttributes(window, &attributes) != noErr ||
       (attributes & kWindowFullZoomAttribute) != kWindowFullZoomAttribute)
        return "FAIL: the Carbon document window lacked its zoom button";
    short zoomPart = inZoomOut;
#else
    SetPortWindowPort(window);
    Point box = {-9, WindowCanvas(window).right - 8};
    LocalToGlobal(&box);
    short zoomPart = 0;
    for(short x = 0; x < 48; ++x, --box.h) {
        WindowRef hit;
        short part = FindWindow(box, &hit);
        if(hit == window && part == inZoomOut) {
            zoomPart = part;
            break;
        }
    }
    if(zoomPart == 0)
        return "FAIL: the Classic document window lacked its zoom box";
#endif
    Rect normal = WindowCanvas(window);
    if(ZoomDocument(window, zoomPart) != noErr)
        return "FAIL: document window zoom failed";
    Rect zoomed = WindowCanvas(window);
    if(zoomed.right <= normal.right || zoomed.bottom <= normal.bottom ||
       ZoomDocument(window, inZoomIn) != noErr)
        return "FAIL: document window zoom did not enlarge or restore it";
    Rect restored = WindowCanvas(window);
    if(!EqualRect(&normal, &restored))
        return "FAIL: document window zoom did not restore the original size";

    const char *result = SmokeDocumentMenus(window);
    if(result != NULL)
        return result;
    result = SmokeTextDrop(window, editor);
    if(result != NULL)
        return result;
    result = SmokeSelectionDrag(window, editor);
    if(result != NULL)
        return result;
    result = SmokeEditorInput(window, editor);
    if(result != NULL)
        return result;
    result = SmokeViewModes(editor, window);
    if(result != NULL)
        return result;
    result = SmokeEditHistory(editor);
    if(result != NULL)
        return result;
    result = SmokeOutline(editor, window);
    if(result != NULL)
        return result;
    result = SmokeTypographyMenus(editor);
    if(result != NULL)
        return result;
    result = SmokeFormatting(editor);
    if(result != NULL)
        return result;
    result = SmokeMarkdownCommands(editor);
    if(result != NULL)
        return result;
    result = SmokeFind(editor, window);
    if(result != NULL)
        return result;
    return SmokeQuickOpenPanel(window);
}

static const char *SmokeEditor(WindowRef window)
{
    const char *result = EditorSmokeTest(GetDocument(window), gATSUITiming, sizeof(gATSUITiming));
    return strcmp(result, "LINEWREN_ATSUI_SMOKE_OK") == 0 ? NULL : result;
}

static const char *SmokeCursor(WindowRef window)
{
    return EditorSmokeCursor(GetDocument(window), window, DrawDocument);
}

static const char *SmokeRecovery(WindowRef window)
{
    return WorkspaceSmokeRecovery(GetDocument(window), window);
}

static const char *SmokeWorkspace(WindowRef window)
{
    const char *result = WorkspaceSmokeTest(GetDocument(window), window, SmokeQuickOpen);
    return strcmp(result, "LINEWREN_WORKSPACE_SMOKE_OK") == 0 ? NULL : result;
}

static const char *SmokeTextLimit(WindowRef window)
{
    return WorkspaceSmokeTextLimit(GetDocument(window), window);
}

static int RunSmokeTests(Boolean editorReady)
{
    static const struct {
        const char *name;
        const char *(*run)(WindowRef);
    } cases[] = {
        {"Window, menu, and editing commands", SmokeApplication},
        {"ATSUI editing and layout", SmokeEditor},
        {"Large-document caret updates", SmokeCursor},
        {"Draft recovery", SmokeRecovery},
        {"Document limits, encoding, and recovery", SmokeTextLimit},
        {"Quick Open large folder", SmokeQuickOpenLarge},
        {"Workspace files and Quick Open", SmokeWorkspace},
        {"Monospace editor and Markdown preview", SmokePreview}
    };
    const unsigned count = sizeof(cases) / sizeof(*cases);
    ClassicTestReport report;
    if(!ClassicTestBegin(&report, count + 1))
        return 1;
    for(unsigned i = 0; i < count; ++i) {
        const char *result = "FAIL: text engine initialization";
        char diagnostic[100];
        if(editorReady) {
            SettingsDefaults(&gSettings);
            static const Str63 unavailableFont = "\pUnavailable Linewren Test Font";
            memcpy(gSettings.font, unavailableFont, sizeof(unavailableFont));
            gFocusMode = false;
            gTypography = EditorDefaultTypography();
            ApplySettings();
            OSStatus status = noErr;
            WindowRef window = NewDocument(&status);
            if(window != NULL && status == noErr) {
                result = cases[i].run(window);
            } else {
                snprintf(diagnostic, sizeof(diagnostic),
                         "FAIL: create the test document (OSStatus %ld, free heap %ld bytes)",
                         (long)status, (long)FreeMem());
                result = diagnostic;
            }
            while(FirstWindow() != NULL)
                CloseDocument(FirstWindow());
        }
        ClassicTestResult(&report, result == NULL, cases[i].name, result);
    }
    const char *settingsResult = SettingsSmokeSave();
    ClassicTestResult(&report, settingsResult == NULL, "Preferences replacement and failed saves",
                      settingsResult);
    if(gQuickOpenTiming[0] != '\0')
        fprintf(report.file, "# %s\n", gQuickOpenTiming);
    char *heap = strchr(gATSUITiming, '\n');
    if(heap != NULL) {
        *heap++ = '\0';
        fprintf(report.file, "# %s\n# %s\n", gATSUITiming, heap);
    }
    return ClassicTestEnd(&report);
}
#endif

#ifndef LINEWREN_SMOKE_TEST
static void RestoreDrafts(WindowRef first)
{
    short index = 0;
    FSSpec file;
    WindowRef window = first;
    while(WorkspaceNextRecovery(&index, &file)) {
        if(window == NULL)
            window = NewDocument(NULL);
        Editor *editor = GetDocument(window);
        if(editor == NULL)
            break;
        OSErr error = WorkspaceRestoreRecovery(editor, window, &file);
        if(error == noErr)
            window = NULL;
        else
            WorkspaceOpenError(EditorWorkspace(editor), window, error);
    }
}
#endif

int main(void)
{
    EventRecord event;

#if !TARGET_API_MAC_CARBON
    /* Give ATSUI and large UTF-16 documents the full application heap. */
    MaxApplZone();
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
#endif
    InitCursor();
    InitContextualMenus();
#ifdef LINEWREN_SMOKE_TEST
    SettingsDefaults(&gSettings);
#else
    SettingsLoad(&gSettings);
#endif

    SetMenuBar(GetNewMBar(128));
    InsertMenu(GetMenu(kViewMenu), 0);
    if(!InitDocumentMenus())
        return 1;
    UpdateThemeMenu();
#if !TARGET_API_MAC_CARBON
    AppendResMenu(GetMenu(kAppleMenu), 'DRVR');
#endif
    DrawMenuBar();

    gTrackDrop = NewDragTrackingHandlerUPP(TrackDrop);
    gReceiveDrop = NewDragReceiveHandlerUPP(ReceiveDrop);
    AEEventHandlerUPP openDocuments = NewAEEventHandlerUPP(OpenDocuments);
    if(openDocuments != NULL)
        AEInstallEventHandler(kCoreEventClass, kAEOpenDocuments, openDocuments, 0, false);
#if TARGET_API_MAC_CARBON
    AEEventHandlerUPP quitApplication = NewAEEventHandlerUPP(QuitApplication);
    if(quitApplication != NULL)
        AEInstallEventHandler(kCoreEventClass, kAEQuitApplication, quitApplication, 0, false);
#endif

    gNextWindowRect = gSettings.window;
#ifdef LINEWREN_SMOKE_TEST
    Boolean editorReady = EditorInit();
    if(editorReady && !InitTypographyMenus()) {
        EditorShutdown();
        editorReady = false;
    }
    int smokeExit = RunSmokeTests(editorReady);
    gRunning = false;
#else
    if(!EditorInit())
        return 1;
    if(!InitTypographyMenus()) {
        EditorShutdown();
        return 1;
    }
    ApplySettings();
    WindowRef first = NewDocument(NULL);
    if(first == NULL)
        gRunning = false;
    else {
#if TARGET_API_MAC_CARBON
        EventTypeSpec textEvent = {kEventClassTextInput, kEventTextInputUnicodeForKeyEvent};
        EventHandlerUPP input = NewEventHandlerUPP(UnicodeInput);
        OSErr inputStatus = input != NULL
            ? InstallApplicationEventHandler(input, 1, &textEvent, NULL, NULL) : memFullErr;
#else
        AEEventHandlerUPP input = NewAEEventHandlerUPP(UnicodeInput);
        OSErr inputStatus = input != NULL
            ? AEInstallEventHandler(kTextServiceClass, kUnicodeNotFromInputMethod, input, 0, false) : memFullErr;
#endif
        InterfaceTypeList interfaces = {kUnicodeDocument};
        if(inputStatus == noErr && NewTSMDocument(1, interfaces, &gTextInput, 0) == noErr) {
            UseInputWindow(gTextInput, true);
            ActivateTSMDocument(gTextInput);
        }
        RestoreDrafts(first);
        StartWheelInput();
    }
#endif

    while(gRunning) {
        if(WaitNextEvent(everyEvent, &event, gQuickOpen.searching && gForeground ? 0 : 6, NULL))
            DispatchEvent(&event);
        else {
            if(gForeground)
                AdvanceQuickOpen();
            WindowRef window = FrontWindow();
            Editor *editor = GetDocument(window);
            if(editor != NULL) {
                SetPortWindowPort(window);
                EditorIdle(editor);
                if(gForeground)
                    WorkspaceCheckExternal(EditorWorkspace(editor), window, false);
            }
            for(PreviewView *preview = gFocusMode ? NULL : gPreviews;
                preview != NULL; preview = preview->next) {
                RefreshPreview(preview);
                if(preview->reader != NULL && preview->ready) {
                    SetPortWindowPort(preview->window);
                    EditorIdle(preview->reader);
                }
            }
        }
        if(gRunning)
            UpdatePreviewCursor();
#if !TARGET_API_MAC_CARBON
        if(gRunning)
            PollWheelInput();
#endif
        for(WindowRef window = FrontWindow(); gRunning && window != NULL; window = GetNextWindow(window)) {
            Editor *editor = GetDocument(window);
            if(editor != NULL)
                WorkspaceIdle(editor, window);
        }
    }

#ifndef LINEWREN_SMOKE_TEST
    SaveSettings();
#endif
    if(gTextInput != NULL)
        DeleteTSMDocument(gTextInput);
    while(FrontWindow() != NULL) {
        WindowRef window = FrontWindow();
#if !TARGET_API_MAC_CARBON
        if(GetWindowKind(window) < 0)
            CloseDeskAcc(GetWindowKind(window));
        else
#endif
            CloseDocument(window);
    }
    if(gTrackDrop != NULL)
        DisposeDragTrackingHandlerUPP(gTrackDrop);
    if(gReceiveDrop != NULL)
        DisposeDragReceiveHandlerUPP(gReceiveDrop);
    if(openDocuments != NULL) {
        AERemoveEventHandler(kCoreEventClass, kAEOpenDocuments, openDocuments, false);
        DisposeAEEventHandlerUPP(openDocuments);
    }
#if TARGET_API_MAC_CARBON
    if(quitApplication != NULL) {
        AERemoveEventHandler(kCoreEventClass, kAEQuitApplication, quitApplication, false);
        DisposeAEEventHandlerUPP(quitApplication);
    }
    if(gPaintRegion != NULL)
        DisposeRgn(gPaintRegion);
#else
    if(gTitleWDEF != NULL)
        DisposeHandle(gTitleWDEF);
#endif
#ifdef LINEWREN_SMOKE_TEST
    if(editorReady)
        EditorShutdown();
    return smokeExit;
#else
#if !TARGET_API_MAC_CARBON
    if(gWheelStarted)
        ISpShutdown();
#endif
    EditorShutdown();
#endif
    return 0;
}
