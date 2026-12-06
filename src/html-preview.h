#ifndef LINEWREN_HTML_PREVIEW_H
#define LINEWREN_HTML_PREVIEW_H

#include "editor.h"

typedef struct HTMLPreview HTMLPreview;

Boolean HTMLPreviewAvailable(void);
HTMLPreview *HTMLPreviewNew(WindowRef window, const Rect *bounds);
void HTMLPreviewDelete(HTMLPreview *preview);
Boolean HTMLPreviewLoad(HTMLPreview *preview, Editor *source, const EditorTheme *theme);
void HTMLPreviewResize(HTMLPreview *preview, const Rect *bounds);
void HTMLPreviewDraw(HTMLPreview *preview, RgnHandle region);
void HTMLPreviewActivate(HTMLPreview *preview, Boolean active);
Boolean HTMLPreviewEvent(HTMLPreview *preview, const EventRecord *event);

#endif
