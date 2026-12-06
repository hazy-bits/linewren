#include "markdown.h"
#include "md4c.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define MARKDOWN_FLAGS (MD_FLAG_PERMISSIVEAUTOLINKS | MD_FLAG_TABLES | \
                        MD_FLAG_TASKLISTS | MD_FLAG_STRIKETHROUGH)

typedef struct {
    const uint16_t *text;
    unsigned length;
    uint16_t *styles;
    unsigned heading, tableHeader, quote, bold, italic, link, strike;
    MD_ATTRIBUTE href;
    uint16_t *url;
    unsigned click, capacity, urlLength;
    MarkdownHeading *headings;
    unsigned headingCount, headingCapacity;
    bool collectHeadings, headingListed;
    uint16_t *prose;
    bool autolink;
} Styling;

static void MarkSource(MD_SOURCE_TYPE kind, MD_OFFSET start, MD_OFFSET end,
                       unsigned level, void *data)
{
    Styling *state = data;
    if(state->styles == NULL)
        return;
    unsigned flags = kMarkdownMarker | level;
    if(kind == MD_SOURCE_LIST)
        flags |= kMarkdownList;
    if(kind == MD_SOURCE_TASK)
        flags |= kMarkdownTask;
    for(unsigned i = start; i < end && i < state->length; ++i)
        state->styles[i] |= flags;
}

static void ChangeBlock(MD_BLOCKTYPE kind, void *detail, Styling *state, int delta)
{
    switch(kind) {
        case MD_BLOCK_H:
            state->heading = delta > 0 ? ((MD_BLOCK_H_DETAIL *)detail)->level : 0;
            state->headingListed = false;
            break;
        case MD_BLOCK_TH: state->tableHeader += delta; break;
        case MD_BLOCK_QUOTE: state->quote += delta; break;
        default: break;
    }
}

static int EnterBlock(MD_BLOCKTYPE kind, void *detail, void *data)
{
    ChangeBlock(kind, detail, data, 1);
    return 0;
}

static int LeaveBlock(MD_BLOCKTYPE kind, void *detail, void *data)
{
    ChangeBlock(kind, detail, data, -1);
    return 0;
}

static void ChangeSpan(MD_SPANTYPE kind, Styling *state, int delta)
{
    switch(kind) {
        case MD_SPAN_STRONG: state->bold += delta; break;
        case MD_SPAN_EM: state->italic += delta; break;
        case MD_SPAN_A:
        case MD_SPAN_IMG: state->link += delta; break;
        case MD_SPAN_DEL: state->strike += delta; break;
        default: break;
    }
}

static int EnterSpan(MD_SPANTYPE kind, void *detail, void *data)
{
    Styling *state = data;
    if(kind == MD_SPAN_A) {
        const MD_SPAN_A_DETAIL *link = detail;
        state->href = link->href;
        state->autolink = link->is_autolink != 0;
    }
    ChangeSpan(kind, state, 1);
    return 0;
}

static int LeaveSpan(MD_SPANTYPE kind, void *detail, void *data)
{
    (void)detail;
    Styling *state = data;
    if(kind == MD_SPAN_A) {
        state->href = (MD_ATTRIBUTE){0};
        state->autolink = false;
    }
    ChangeSpan(kind, state, -1);
    return 0;
}

static void CollectHeading(Styling *state, unsigned start, unsigned end)
{
    if(state->headingListed) {
        MarkdownHeading *heading = &state->headings[state->headingCount - 1];
        if(end > heading->end)
            heading->end = end;
        return;
    }
    if(state->headingCount == state->headingCapacity) {
        unsigned capacity = state->headingCapacity ? state->headingCapacity * 2 : 16;
        MarkdownHeading *headings = realloc(state->headings, capacity * sizeof(*headings));
        if(headings == NULL) {
            state->collectHeadings = false;
            return;
        }
        state->headings = headings;
        state->headingCapacity = capacity;
    }
    state->headings[state->headingCount++] = (MarkdownHeading){start, end, state->heading};
    state->headingListed = true;
}

static int StyleText(MD_TEXTTYPE kind, const MD_CHAR *text, MD_SIZE length, void *data)
{
    Styling *state = data;
    /* MD4C also emits synthetic spaces and line breaks from its own buffers. */
    uintptr_t source = (uintptr_t)state->text, address = (uintptr_t)text;
    if(address < source || (address - source) / sizeof(*text) >= state->length)
        return 0;
    unsigned start = (address - source) / sizeof(*text);
    if(length > state->length - start)
        return 0;
    if(state->prose != NULL) {
        if(kind == MD_TEXT_NORMAL && !state->autolink)
            memcpy(state->prose + start, text, length * sizeof(*text));
        return 0;
    }
    if(state->styles == NULL) {
        if(state->click >= start && state->click - start < length &&
           state->href.size != 0 && state->href.size <= state->capacity) {
            state->urlLength = state->href.size;
            memcpy(state->url, state->href.text, state->urlLength * sizeof(*state->url));
        }
        return 0;
    }

    if(state->collectHeadings && state->heading != 0 && length != 0)
        CollectHeading(state, start, start + length);
    unsigned flags = state->heading;
    if(state->bold || state->heading || state->tableHeader)
        flags |= kMarkdownBold;
    if(state->italic)
        flags |= kMarkdownItalic;
    if(state->link)
        flags |= kMarkdownLink;
    if(kind == MD_TEXT_CODE)
        flags |= kMarkdownCode;
    if(kind == MD_TEXT_HTML || state->strike || state->quote)
        flags |= kMarkdownMuted;
    for(unsigned i = start; i < start + length; ++i)
        state->styles[i] |= flags;
    return 0;
}

static int ParseMarkdown(Styling *state)
{
    static const MD_PARSER parser = {
        .flags = MARKDOWN_FLAGS | MD_FLAG_LINEWREN_EDIT_LISTS,
        .enter_block = EnterBlock, .leave_block = LeaveBlock,
        .enter_span = EnterSpan, .leave_span = LeaveSpan,
        .text = StyleText, .source = MarkSource
    };
    return md_parse(state->text, state->length, &parser, state);
}

uint16_t *MarkdownStylesWithOutline(const uint16_t *text, unsigned length,
                                    MarkdownHeading **headings, unsigned *count)
{
    uint16_t *styles = calloc(length, sizeof(*styles));
    Styling state = {.text = text, .length = length, .styles = styles,
                     .collectHeadings = headings != NULL};
    if(styles != NULL && ParseMarkdown(&state) != 0) {
        free(state.headings);
        state.headings = NULL;
        state.headingCount = 0;
        free(styles);
        styles = NULL;
    }
    if(headings != NULL) {
        *headings = state.headings;
        *count = state.headingCount;
    }
    return styles;
}

uint16_t *MarkdownStyles(const uint16_t *text, unsigned length)
{
    return MarkdownStylesWithOutline(text, length, NULL, NULL);
}

unsigned MarkdownLinkAt(const uint16_t *text, unsigned length, unsigned at,
                        uint16_t *url, unsigned capacity)
{
    Styling state = {.text = text, .length = length, .click = at,
                     .url = url, .capacity = capacity};
    return ParseMarkdown(&state) == 0 ? state.urlLength : 0;
}

bool MarkdownSpellingText(const uint16_t *text, unsigned length, uint16_t *prose)
{
    for(unsigned i = 0; i < length; ++i)
        prose[i] = text[i] == '\r' || text[i] == '\n' ? text[i] : ' ';
    Styling state = {.text = text, .length = length, .prose = prose};
    return ParseMarkdown(&state) == 0;
}

typedef struct {
    MarkdownPreview result;
    Styling style;
    unsigned capacity, limit, breaks, column, depth, cell;
    bool inCell;
    unsigned list[32]; /* UINT_MAX denotes an unordered list. */
} Preview;

static int PreviewAppend(Preview *preview, uint16_t ch, uint16_t style)
{
    if(preview->inCell && ch == '\r')
        ch = ' ';
    MarkdownPreview *result = &preview->result;
    if(result->length == preview->limit)
        return 1;
    if(result->length == preview->capacity) {
        unsigned size = preview->capacity == 0 ? 256 : preview->capacity * 2;
        if(size > preview->limit)
            size = preview->limit;
        uint16_t *text = realloc(result->text, size * sizeof(*text));
        if(text == NULL)
            return 1;
        result->text = text;
        uint16_t *styles = realloc(result->styles, size * sizeof(*styles));
        if(styles == NULL)
            return 1;
        result->styles = styles;
        preview->capacity = size;
    }
    unsigned indent = preview->depth + preview->style.quote;
    if(indent > kPreviewMaxIndent)
        indent = kPreviewMaxIndent;
    if(ch != '\r') {
        style |= indent << kPreviewIndentShift;
        if(preview->style.quote)
            style |= kPreviewQuote;
    }
    result->text[result->length] = ch;
    result->styles[result->length++] = style;
    preview->column = ch == '\r' ? 0 : preview->column + 1;
    return 0;
}

static int PreviewStart(Preview *preview)
{
    unsigned breaks = preview->breaks;
    preview->breaks = 0;
    unsigned length = preview->result.length;
    if(length == 0)
        return 0;
    if(preview->result.text[length - 1] == '\r' && breaks != 0)
        --breaks;
    while(breaks-- != 0) {
        if(PreviewAppend(preview, '\r', 0))
            return 1;
    }
    return 0;
}

static void PreviewGap(Preview *preview, unsigned breaks)
{
    if(breaks > preview->breaks)
        preview->breaks = breaks;
}

static int PreviewItem(Preview *preview, const MD_BLOCK_LI_DETAIL *item)
{
    if(PreviewStart(preview))
        return 1;
    unsigned number = preview->depth <= sizeof(preview->list) / sizeof(*preview->list)
        ? preview->list[preview->depth - 1] : UINT_MAX;
    if(number != UINT_MAX)
        ++preview->list[preview->depth - 1];
    if(item->is_task || number == UINT_MAX) {
        /* ATSUI gives the marker space the same width as a block indent. */
        uint16_t mark = kMarkdownList;
        if(item->is_task)
            mark |= kMarkdownTask | (item->task_mark == ' ' ? 0 : kMarkdownTaskChecked);
        return PreviewAppend(preview, 0x00a0, mark);
    } else {
        uint16_t digits[10];
        unsigned count = 0;
        do {
            digits[count++] = '0' + number % 10;
            number /= 10;
        } while(number != 0);
        uint16_t mark = kMarkdownMarker | kMarkdownList;
        while(count != 0) {
            if(PreviewAppend(preview, digits[--count], mark))
                return 1;
            mark = kMarkdownMarker;
        }
        if(PreviewAppend(preview, '.', kMarkdownMarker))
            return 1;
    }
    return PreviewAppend(preview, 0x00a0, 0);
}

static int PreviewEnterBlock(MD_BLOCKTYPE kind, void *detail, void *data)
{
    Preview *preview = data;
    ChangeBlock(kind, detail, &preview->style, 1);
    switch(kind) {
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
            if(preview->depth < sizeof(preview->list) / sizeof(*preview->list))
                preview->list[preview->depth] = kind == MD_BLOCK_OL
                    ? ((const MD_BLOCK_OL_DETAIL *)detail)->start : UINT_MAX;
            PreviewGap(preview, preview->depth++ == 0 ? 2 : 1);
            break;
        case MD_BLOCK_LI:
            return PreviewItem(preview, detail);
        case MD_BLOCK_HR:
            if(PreviewStart(preview))
                return 1;
            for(unsigned i = 0; i < 8; ++i) {
                if(PreviewAppend(preview, 0x2500, kMarkdownMarker))
                    return 1;
            }
            break;
        case MD_BLOCK_TR:
            preview->cell = 0;
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD: {
            if(preview->cell++ == 0 ? PreviewStart(preview) : PreviewAppend(preview, ' ', 0))
                return 1;
            MD_ALIGN align = ((const MD_BLOCK_TD_DETAIL *)detail)->align;
            uint16_t style = kPreviewTableCell;
            style |= align == MD_ALIGN_CENTER ? kPreviewAlignCenter :
                     align == MD_ALIGN_RIGHT ? kPreviewAlignRight : kPreviewAlignLeft;
            if(kind == MD_BLOCK_TH)
                style |= kMarkdownBold;
            if(PreviewAppend(preview, 0x2502, style) || PreviewAppend(preview, ' ', 0))
                return 1;
            preview->inCell = true;
            break;
        }
        default: break;
    }
    return 0;
}

static int PreviewLeaveBlock(MD_BLOCKTYPE kind, void *detail, void *data)
{
    Preview *preview = data;
    ChangeBlock(kind, detail, &preview->style, -1);
    switch(kind) {
        case MD_BLOCK_UL:
        case MD_BLOCK_OL:
            PreviewGap(preview, --preview->depth == 0 ? 2 : 1);
            break;
        case MD_BLOCK_TH:
        case MD_BLOCK_TD:
            preview->inCell = false;
            break;
        case MD_BLOCK_LI:
        case MD_BLOCK_TR:
            PreviewGap(preview, 1);
            break;
        case MD_BLOCK_P:
        case MD_BLOCK_H:
        case MD_BLOCK_HR:
        case MD_BLOCK_QUOTE:
        case MD_BLOCK_CODE:
        case MD_BLOCK_TABLE:
            PreviewGap(preview, 2);
            break;
        default: break;
    }
    return 0;
}

static int PreviewEnterSpan(MD_SPANTYPE kind, void *detail, void *data)
{
    (void)detail;
    ChangeSpan(kind, &((Preview *)data)->style, 1);
    return 0;
}

static int PreviewLeaveSpan(MD_SPANTYPE kind, void *detail, void *data)
{
    (void)detail;
    ChangeSpan(kind, &((Preview *)data)->style, -1);
    return 0;
}

static uint32_t PreviewEntity(const uint16_t *text, unsigned length)
{
    if(text[1] == '#') {
        unsigned i = 2, base = 10;
        uint32_t code = 0;
        if(text[i] == 'x' || text[i] == 'X') {
            ++i;
            base = 16;
        }
        for(; i + 1 < length; ++i) {
            uint16_t ch = text[i];
            unsigned digit = ch <= '9' ? ch - '0' : (ch | 0x20) - 'a' + 10;
            code = code * base + digit;
            if(code > 0x10ffff)
                return 0xfffd;
        }
        return code != 0 && (code < 0xd800 || code > 0xdfff) ? code : 0xfffd;
    }
    static const struct { const char *name; uint16_t code; } entities[] = {
        {"&amp;", '&'}, {"&lt;", '<'}, {"&gt;", '>'}, {"&quot;", '"'}, {"&apos;", '\''},
        {"&nbsp;", 0x00a0}, {"&copy;", 0x00a9}, {"&reg;", 0x00ae}, {"&trade;", 0x2122},
        {"&ndash;", 0x2013}, {"&mdash;", 0x2014}, {"&hellip;", 0x2026}
    };
    for(unsigned i = 0; i < sizeof(entities) / sizeof(*entities); ++i) {
        const char *name = entities[i].name;
        unsigned j = 0;
        while(j < length && name[j] != 0 && text[j] == (unsigned char)name[j])
            ++j;
        if(j == length && name[j] == 0)
            return entities[i].code;
    }
    return 0;
}

static int PreviewText(MD_TEXTTYPE kind, const MD_CHAR *text, MD_SIZE length, void *data)
{
    Preview *preview = data;
    if(kind == MD_TEXT_HTML)
        return 0;
    if(PreviewStart(preview))
        return 1;
    const Styling *style = &preview->style;
    uint16_t flags = style->heading;
    if(style->bold || style->heading || style->tableHeader)
        flags |= kMarkdownBold;
    if(style->italic || style->quote)
        flags |= kMarkdownItalic;
    if(style->link)
        flags |= kMarkdownLink;
    if(style->strike)
        flags |= kMarkdownMuted;
    if(kind == MD_TEXT_CODE)
        flags |= kMarkdownCode;
    if(kind == MD_TEXT_BR || kind == MD_TEXT_SOFTBR)
        return PreviewAppend(preview, kind == MD_TEXT_BR ? '\r' : ' ', flags);
    if(kind == MD_TEXT_NULLCHAR)
        return PreviewAppend(preview, 0xfffd, flags);
    if(kind == MD_TEXT_ENTITY) {
        uint32_t code = PreviewEntity(text, length);
        if(code > 0xffff) {
            code -= 0x10000;
            return PreviewAppend(preview, 0xd800 + (code >> 10), flags) ||
                   PreviewAppend(preview, 0xdc00 + (code & 0x3ff), flags);
        }
        if(code != 0)
            return PreviewAppend(preview, code == '\n' ? '\r' : code, flags);
    }
    for(unsigned i = 0; i < length; ++i) {
        if(kind == MD_TEXT_CODE && text[i] == '\t') {
            do {
                if(PreviewAppend(preview, ' ', flags))
                    return 1;
            } while(preview->column % 4 != 0);
        } else if(PreviewAppend(preview, text[i] == '\n' ? '\r' : text[i], flags)) {
            return 1;
        }
    }
    return 0;
}

bool MarkdownRender(const uint16_t *text, unsigned length, unsigned limit, MarkdownPreview *out)
{
    static const MD_PARSER parser = {
        .flags = MARKDOWN_FLAGS, .enter_block = PreviewEnterBlock, .leave_block = PreviewLeaveBlock,
        .enter_span = PreviewEnterSpan, .leave_span = PreviewLeaveSpan, .text = PreviewText
    };
    Preview preview = {.limit = limit};
    *out = (MarkdownPreview){0};
    if(length != 0 && md_parse(text, length, &parser, &preview) != 0) {
        free(preview.result.text);
        free(preview.result.styles);
        return false;
    }
    *out = preview.result;
    return true;
}

typedef struct {
    unsigned line, mark, markEnd, content, column, contentColumn;
    unsigned number;
    bool ordered, task;
} ListItem;

static bool Blank(uint16_t ch) { return ch == ' ' || ch == '\t'; }
static bool Break(uint16_t ch) { return ch == '\r' || ch == '\n'; }
static unsigned NextColumn(unsigned column, uint16_t ch)
{
    return ch == '\t' ? (column + 4) & ~3u : column + 1;
}

/* Keep the editing operation local to one item line. The parser decides
   whether a prefix is a list marker (including when inside code or HTML). */
static bool ReadItem(const uint16_t *text, const uint16_t *styles, unsigned line,
                     unsigned end, ListItem *item)
{
    unsigned mark = line, column = 0;
    while(mark < end && Blank(text[mark])) {
        column = NextColumn(column, text[mark]);
        ++mark;
    }
    if(mark == end || !(styles[mark] & kMarkdownList))
        return false;
    unsigned pos = mark;
    unsigned number = 0;
    while(pos < end && text[pos] >= '0' && text[pos] <= '9')
        number = number * 10 + text[pos++] - '0';
    bool ordered = pos != mark;
    unsigned markEnd = pos + 1, contentColumn = column + markEnd - mark;
    pos = markEnd;
    while(pos < end && Blank(text[pos]))
        contentColumn = NextColumn(contentColumn, text[pos++]);
    if(pos == markEnd || pos == end || contentColumn - column - (markEnd - mark) > 4)
        contentColumn = column + markEnd - mark + 1;
    bool task = end - pos >= 3 && (styles[pos] & kMarkdownTask);
    if(task) {
        pos += 3;
        while(pos < end && Blank(text[pos]))
            ++pos;
    }
    *item = (ListItem){line, mark, markEnd, pos, column, contentColumn, number, ordered, task};
    return true;
}

bool MarkdownToggleTask(const uint16_t *text, const uint16_t *styles, unsigned length,
                        unsigned at, MarkdownEdit *edit)
{
    if(at >= length || !(styles[at] & kMarkdownTask))
        return false;
    unsigned mark = at;
    while(mark > 0 && at - mark < 2 && text[mark] != '[')
        --mark;
    if(length - mark < 3 || text[mark] != '[' || text[mark + 2] != ']')
        return false;
    *edit = (MarkdownEdit){.start = mark + 1, .end = mark + 2, .length = 1,
                           .text = {text[mark + 1] == ' ' ? 'x' : ' '}};
    return true;
}

bool MarkdownPrefixEdit(const uint16_t *text, const uint16_t *styles, unsigned length,
                        unsigned caret, MarkdownPrefix prefix, MarkdownEdit *edit)
{
    static const uint16_t *const markers[] = {u"# ", u"> ", u"- ", u"- [ ] "};
    unsigned line = caret, end = caret;
    while(line > 0 && !Break(text[line - 1]))
        --line;
    while(end < length && !Break(text[end]))
        ++end;
    unsigned start = line;
    while(start < end && Blank(text[start]))
        ++start;
    *edit = (MarkdownEdit){.start = start, .end = start};
    ListItem item;
    if(start < end && (styles[start] & kMarkdownCode))
        return false;
    if((prefix == kListPrefix || prefix == kTaskPrefix) &&
       ReadItem(text, styles, line, end, &item)) {
        if(prefix == kListPrefix) {
            edit->end = item.content;
        } else {
            start = item.markEnd;
            while(start < end && Blank(text[start]))
                ++start;
            edit->start = start;
            edit->end = item.task ? item.content : start;
            if(!item.task) {
                const uint16_t *marker = start == item.markEnd ? u" [ ] " : u"[ ] ";
                while(*marker)
                    edit->text[edit->length++] = *marker++;
            }
        }
    } else if(prefix == kQuotePrefix && start < end && text[start] == '>') {
        edit->end = start + 1;
        if(edit->end < end && Blank(text[edit->end]))
            ++edit->end;
    } else if(prefix == kHeadingPrefix && start < end && text[start] == '#' &&
              (styles[start] & (kMarkdownHeadingMask | kMarkdownMarker)) != 0) {
        while(edit->end < end && text[edit->end] == '#')
            ++edit->end;
        while(edit->end < end && Blank(text[edit->end]))
            ++edit->end;
    } else {
        const uint16_t *marker = markers[prefix];
        while(*marker)
            edit->text[edit->length++] = *marker++;
    }
    return true;
}

static bool ContinueItem(const uint16_t *text, const ListItem *item, unsigned end,
                         unsigned caret, MarkdownEdit *edit)
{
    if(caret < item->markEnd)
        return false;
    if(item->content == end) {
        edit->start = item->mark;
        edit->end = end;
        edit->caret = item->mark;
        return true;
    }
    if(caret < item->content)
        return false;
    unsigned indent = item->mark - item->line;
    if(indent + 16 > sizeof(edit->text) / sizeof(edit->text[0]))
        return false;
    edit->start = edit->end = caret;
    edit->text[edit->length++] = '\r';
    memcpy(edit->text + edit->length, text + item->line, indent * sizeof(*text));
    edit->length += indent;
    if(item->ordered) {
        unsigned number = item->number == 999999999 ? item->number : item->number + 1;
        unsigned divisor = 1;
        while(number / divisor >= 10)
            divisor *= 10;
        for(; divisor != 0; divisor /= 10)
            edit->text[edit->length++] = '0' + number / divisor % 10;
    }
    edit->text[edit->length++] = text[item->markEnd - 1];
    edit->text[edit->length++] = ' ';
    if(item->task) {
        edit->text[edit->length++] = '[';
        edit->text[edit->length++] = ' ';
        edit->text[edit->length++] = ']';
        edit->text[edit->length++] = ' ';
    }
    edit->caret = caret + edit->length;
    return true;
}

static unsigned LineStart(const uint16_t *text, unsigned offset)
{
    while(offset > 0 && !Break(text[offset - 1]))
        --offset;
    return offset;
}

static bool ChangeIndent(const uint16_t *text, const uint16_t *styles, const ListItem *item,
                         unsigned caret, bool indent, MarkdownEdit *edit)
{
    unsigned target = 0, line = item->line;
    /* Nest under the preceding sibling, using its content column. Outdent to
       the preceding parent's marker column (usually 2 or 3 spaces away). */
    while(line > 0) {
        unsigned end = line - 1;
        if(end > 0 && text[end] == '\n' && text[end - 1] == '\r')
            --end;
        line = LineStart(text, end);
        ListItem previous;
        if(!ReadItem(text, styles, line, end, &previous)) {
            if(line < end && !Blank(text[line]))
                break;
            continue;
        }
        if(indent && previous.column == item->column) {
            target = previous.contentColumn;
            break;
        }
        if(previous.column < item->column) {
            if(!indent)
                target = previous.column;
            break;
        }
    }
    if((indent && target <= item->column) || (!indent && item->column == 0) ||
       target > sizeof(edit->text) / sizeof(edit->text[0]))
        return false;
    edit->start = item->line;
    edit->end = item->mark;
    edit->length = target;
    edit->caret = item->line + target + (caret >= item->mark ? caret - item->mark : 0);
    for(unsigned i = 0; i < target; ++i)
        edit->text[i] = ' ';
    /* A nested ordered list must start at 1 to interrupt its parent's text. */
    if(indent && item->ordered && item->number != 1 &&
       target + 1 < sizeof(edit->text) / sizeof(edit->text[0])) {
        unsigned digits = item->markEnd - item->mark - 1;
        edit->end += digits;
        edit->text[edit->length++] = '1';
        if(caret > item->mark)
            edit->caret = caret < edit->end ? item->line + target + 1
                                           : edit->caret - digits + 1;
    }
    return true;
}

bool MarkdownListEdit(const uint16_t *text, unsigned length, unsigned caret,
                      MarkdownListAction action, MarkdownEdit *edit)
{
    unsigned line = LineStart(text, caret), end = caret;
    while(end < length && !Break(text[end]))
        ++end;
    /* Ordinary Return and Tab need no parser work when the line cannot be a list. */
    unsigned mark = line;
    while(mark < end && Blank(text[mark]))
        ++mark;
    if(mark == end || (text[mark] != '-' && text[mark] != '+' && text[mark] != '*' &&
                      !(text[mark] >= '0' && text[mark] <= '9')))
        return false;
    uint16_t *styles = MarkdownStyles(text, length);
    if(styles == NULL)
        return false;
    ListItem item;
    bool handled = false;
    if(ReadItem(text, styles, line, end, &item)) {
        edit->length = 0;
        handled = action == kContinueList
            ? ContinueItem(text, &item, end, caret, edit)
            : ChangeIndent(text, styles, &item, caret, action == kIndentList, edit);
        /* A Tab with no valid sibling is a no-op, rather than turning a list
           marker into an indented code block. */
        if(!handled && action != kContinueList) {
            edit->start = edit->end = edit->caret = caret;
            handled = true;
        }
    }
    free(styles);
    return handled;
}
