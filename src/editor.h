#ifndef LINEWREN_EDITOR_H
#define LINEWREN_EDITOR_H

#include <Events.h>
#if TARGET_API_MAC_CARBON
#include <CFString.h>
#else
#include "classic-spelling.h"
#endif
#include <Windows.h>
#include <stddef.h>
#include "text-files.h"

typedef struct Editor Editor;

enum { kSearchFieldLimit = 255 };
typedef struct {
    UniChar text[kSearchFieldLimit];
    unsigned length;
} SearchField;

enum { kEditorScrollbarWidth = 16 };
enum { kEditorFocusNone, kEditorFocusLine, kEditorFocusParagraph };

/* These values match the Edit menu resource. */
enum {
    kUndoItem = 1,
    kRedoItem = 2,
    kCutItem = 3,
    kCopyItem = 4,
    kPasteItem = 5,
    kClearItem = 6,
    kSelectAllItem = 7,
    kBoldItem = 9,
    kItalicItem = 10,
    kLinkItem = 17,
    kHeadingItem = 18,
    kQuoteItem = 19,
    kListItem = 20,
    kTaskItem = 21
};

Boolean EditorInit(void);
void EditorShutdown(void);
Editor *EditorNew(WindowRef window, const Rect *view, OSStatus *status);
void EditorDelete(Editor *editor);
void EditorCheckSpelling(Editor *editor, WindowRef window);
void EditorReviewSpelling(Editor *editor, WindowRef window,
                          void (*languageLabel)(Editor *, Str255),
                          Boolean (*chooseLanguage)(Editor *, WindowRef, Point));
#if TARGET_API_MAC_CARBON
CFStringRef EditorSpellingLanguage(const Editor *editor);
CFStringRef EditorSpellingOverride(const Editor *editor);
void EditorSetSpellingLanguage(Editor *editor, CFStringRef language);
#else
ClassicSpellingLanguage EditorSpellingLanguage(const Editor *editor);
void EditorSetSpellingLanguage(Editor *editor, ClassicSpellingLanguage language);
#endif
void EditorSetLiveSpelling(Editor *editor, Boolean enabled);
/* A NULL update region is a direct draw outside the window update handler. */
void EditorDraw(Editor *editor, RgnHandle update);
void EditorResize(Editor *editor, const Rect *view, const Rect *outline);
void EditorActivate(Editor *editor, Boolean active);
void EditorClick(Editor *editor, const EventRecord *event);
Boolean EditorDropText(Editor *editor, Point point, Handle data, OSType flavor);
RgnHandle EditorTextDragRegion(Editor *editor, Point point);
Handle EditorCopySelectedText(Editor *editor);
Rect EditorTextDropCaret(Editor *editor, Point point, Boolean copy);
Boolean EditorDropSelection(Editor *editor, Point point, Boolean copy);
Boolean EditorContextMenu(Editor *editor, Point point, SearchField *find);
Boolean EditorFindSelection(const Editor *editor, SearchField *query);
void EditorInsertText(Editor *editor, const UniChar *text, unsigned length);
Boolean EditorDecodeKey(unsigned char key, UniChar *character);
unsigned EditorDecodeRoman(const char *input, unsigned length, UniChar *text);
int EditorUnicodeEqual(const UniChar *left, const UniChar *right, size_t length);
void EditorKey(Editor *editor, const EventRecord *event);
void EditorIdle(Editor *editor);
Boolean EditorCanUndo(Editor *editor);
Boolean EditorCanRedo(Editor *editor);
void EditorCommand(Editor *editor, short item);
unsigned EditorSearch(Editor *editor, const SearchField *text, short direction, unsigned *ordinal);
unsigned EditorReplaceText(Editor *editor, const SearchField *find,
                           const SearchField *replacement, Boolean all);

typedef struct {
    RGBColor page;
    RGBColor text;
    RGBColor marker;
    RGBColor secondary;
    RGBColor caret;
    RGBColor panel;
    RGBColor divider;
} EditorTheme;

void EditorScrollLines(Editor *editor, short lines);
void EditorSetTheme(Editor *editor, const EditorTheme *theme);
void EditorSetMarkdown(Editor *editor, Boolean markdown);
size_t EditorWordCount(Editor *editor);
size_t EditorCharacterCount(Editor *editor);
void EditorSetTypewriter(Editor *editor, Boolean enabled);
void EditorSetFocusMode(Editor *editor, unsigned mode);
unsigned EditorOutlineCount(const Editor *editor);
Boolean EditorOutlineReady(const Editor *editor);
unsigned EditorOutlinePage(Editor *editor, unsigned rows, short direction);
unsigned EditorOutlineCurrent(const Editor *editor);
Boolean EditorOutlineLabel(Editor *editor, unsigned index, Str255 label, unsigned *level);
void EditorJumpToHeading(Editor *editor, unsigned index);
Boolean EditorIsMarkdown(Editor *editor);
typedef struct {
    short family;
    short points;
    signed char lineSpacing; /* Pixel adjustment to the font's line height. */
    Boolean monospace;
} EditorTypography;

EditorTypography EditorDefaultTypography(void);
Boolean EditorFontAvailable(short family);
Boolean EditorMonospaceFamily(short *family);
Boolean EditorSetTypography(Editor *editor, EditorTypography typography);

Editor *EditorNewPreview(WindowRef window, const Rect *view);
Boolean EditorRenderPreview(Editor *preview, const Editor *source, Boolean keepPosition);
unsigned EditorRevision(const Editor *editor);
unsigned EditorDocumentVersion(const Editor *editor);
void EditorPreviewClick(Editor *preview, Point point);
void EditorPreviewKey(Editor *preview, unsigned char key);
void EditorHidePreview(Editor *preview);

/* The editor owns text after a successful call. */
OSStatus EditorTakeText(Editor *editor, Handle text);
OSStatus EditorTakeDocument(Editor *editor, Handle text, Boolean markdown);
OSStatus EditorEncodeText(Editor *editor, Handle *bytes);
OSStatus EditorEncodeFile(Editor *editor, TextFileFormat format, Handle *bytes);

#ifdef LINEWREN_SMOKE_TEST
Boolean EditorAllSelected(Editor *editor);
Boolean EditorIsEmpty(Editor *editor);
Boolean EditorSelectionAt(Editor *editor, unsigned anchor, unsigned caret);
unsigned EditorTopOffset(Editor *editor);
Boolean EditorPreviewGeometryMatches(Editor *editor);
Boolean EditorTypographyMatches(Editor *editor, EditorTypography typography);
const char *EditorSmokeTest(Editor *editor, char *timing, unsigned timingSize);
const char *EditorSmokeCursor(Editor *editor, WindowRef window, void (*drawWindow)(WindowRef));
#endif

#endif
