#include "mac-toolbox.h"
#include "html-preview.h"
#include "md4c-html.h"

#include <HTMLRendering.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kHTMLLimit = 512 * 1024 };

typedef struct {
    char *data;
    unsigned length, capacity;
    Boolean failed;
} HTMLBuffer;

struct HTMLPreview {
    HRReference renderer;
    WindowRef window;
    Rect bounds;
    RgnHandle clip, damage;
    HTMLBuffer page;
    Boolean loaded;
};

static void AppendHTML(HTMLBuffer *buffer, const char *text, unsigned length)
{
    if(buffer->failed || length == 0)
        return;
    unsigned needed = buffer->length + length + 1;
    if(needed > kHTMLLimit) {
        buffer->failed = true;
        return;
    }
    if(needed > buffer->capacity) {
        unsigned capacity = buffer->capacity != 0 ? buffer->capacity : 1024;
        while(capacity < needed)
            capacity *= 2;
        char *data = realloc(buffer->data, capacity);
        if(data == NULL) {
            buffer->failed = true;
            return;
        }
        buffer->data = data;
        buffer->capacity = capacity;
    }
    memcpy(buffer->data + buffer->length, text, length);
    buffer->length += length;
    buffer->data[buffer->length] = 0;
}

/* Classic's HTML reader can consume an ASCII document with numeric references. */
static void CollectHTML(const MD_CHAR *text, MD_SIZE length, void *context)
{
    HTMLBuffer *buffer = context;
    for(unsigned i = 0; i < length && !buffer->failed;) {
        unsigned start = i;
        while(i < length && (unsigned char)text[i] < 0x80)
            ++i;
        AppendHTML(buffer, text + start, i - start);
        if(i == length)
            break;
        unsigned lead = (unsigned char)text[i++];
        unsigned bytes = lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
        unsigned code = lead & (0x7f >> bytes);
        for(unsigned j = 1; j < bytes && i < length; ++j)
            code = (code << 6) | ((unsigned char)text[i++] & 0x3f);
        char entity[16];
        int count = snprintf(entity, sizeof(entity), "&#%u;", code);
        if(count > 0)
            AppendHTML(buffer, entity, count);
    }
}

Boolean HTMLPreviewAvailable(void)
{
    return HRHTMLRenderingLibAvailable();
}

static void RestorePort(HTMLPreview *preview)
{
    SetPortWindowPort(preview->window);
    SetOrigin(0, 0);
    SetClip(preview->clip);
}

HTMLPreview *HTMLPreviewNew(WindowRef window, const Rect *bounds)
{
    if(!HTMLPreviewAvailable())
        return NULL;
    HTMLPreview *preview = calloc(1, sizeof(*preview));
    if(preview == NULL)
        return NULL;
    preview->window = window;
    preview->bounds = *bounds;
    preview->clip = NewRgn();
    preview->damage = NewRgn();
    if(preview->clip == NULL || preview->damage == NULL) {
        HTMLPreviewDelete(preview);
        return NULL;
    }
    GetClip(preview->clip);
    OSStatus status = HRNewReference(&preview->renderer, kHRRendererHTML32Type,
                                    (GrafPtr)GetWindowPort(window));
    if(status == noErr)
        status = HRSetRenderingRect(preview->renderer, bounds);
    if(status == noErr)
        status = HRSetScrollbarState(preview->renderer, eHRScrollbarAuto, eHRScrollbarAuto);
    RestorePort(preview);
    if(status != noErr) {
        HTMLPreviewDelete(preview);
        return NULL;
    }
    return preview;
}

void HTMLPreviewDelete(HTMLPreview *preview)
{
    if(preview->renderer != NULL)
        HRDisposeReference(preview->renderer);
    if(preview->clip != NULL)
        DisposeRgn(preview->clip);
    if(preview->damage != NULL)
        DisposeRgn(preview->damage);
    free(preview->page.data);
    free(preview);
}

Boolean HTMLPreviewLoad(HTMLPreview *preview, Editor *source, const EditorTheme *theme)
{
    static const unsigned flags = MD_FLAG_NOHTML | MD_FLAG_PERMISSIVEAUTOLINKS |
        MD_FLAG_TABLES | MD_FLAG_TASKLISTS | MD_FLAG_STRIKETHROUGH;
    Handle bytes;
    if(EditorEncodeText(source, &bytes) != noErr)
        return false;
    char header[100];
    int length = snprintf(header, sizeof(header), "<html><body bgcolor=\"#%02X%02X%02X\" text=\"#%02X%02X%02X\">",
        theme->page.red >> 8, theme->page.green >> 8, theme->page.blue >> 8,
        theme->text.red >> 8, theme->text.green >> 8, theme->text.blue >> 8);
    HTMLBuffer page = {0};
    AppendHTML(&page, header, length);
    HLock(bytes);
    int status = md_html(*bytes, GetHandleSize(bytes), CollectHTML, &page,
                         flags, MD_HTML_FLAG_LINEWREN_CLASSIC);
    DisposeHandle(bytes);
    AppendHTML(&page, "</body></html>", sizeof("</body></html>") - 1);
    if(status != 0 || page.failed) {
        free(page.data);
        return false;
    }
    if(preview->loaded && preview->page.length == page.length &&
       memcmp(preview->page.data, page.data, page.length) == 0) {
        free(page.data);
        return true;
    }
    GetClip(preview->clip);
    status = HRGoToPtr(preview->renderer, page.data, page.length, false, true);
    RestorePort(preview);
    free(preview->page.data);
    preview->page = page;
    preview->loaded = status == noErr;
    if(!preview->loaded)
        return false;
    InvalidateRect(&preview->bounds);
    return true;
}

void HTMLPreviewResize(HTMLPreview *preview, const Rect *bounds)
{
    preview->bounds = *bounds;
    GetClip(preview->clip);
    HRSetRenderingRect(preview->renderer, bounds);
    RestorePort(preview);
}

void HTMLPreviewDraw(HTMLPreview *preview, RgnHandle region)
{
    GetClip(preview->clip);
    RectRgn(preview->damage, &preview->bounds);
    if(region != NULL)
        SectRgn(preview->damage, region, preview->damage);
    SectRgn(preview->damage, preview->clip, preview->damage);
    if(!EmptyRgn(preview->damage))
        HRDraw(preview->renderer, preview->damage);
    RestorePort(preview);
}

void HTMLPreviewActivate(HTMLPreview *preview, Boolean active)
{
    GetClip(preview->clip);
    if(active)
        HRActivate(preview->renderer);
    else
        HRDeactivate(preview->renderer);
    RestorePort(preview);
}

Boolean HTMLPreviewEvent(HTMLPreview *preview, const EventRecord *event)
{
    SetPortWindowPort(preview->window);
    GetClip(preview->clip);
    Boolean handled = HRIsHREvent(event);
    RestorePort(preview);
    return handled;
}
