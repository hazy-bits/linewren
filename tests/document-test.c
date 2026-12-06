#include "document.h"
#include "classic-spelling.h"
#include "markdown.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

static DocumentKind Kind(const char *name, unsigned type)
{
    const unsigned char *bytes = (const unsigned char *)name;
    unsigned length = 0;
    while(bytes[length] != 0)
        ++length;
    return DocumentKindForName(bytes, length, type);
}

static void CheckMarkdownActions(void)
{
    static const uint16_t note[] = u"# Heading\r\r- [ ] Task\r- Plain";
    unsigned length = sizeof(note) / sizeof(*note) - 1;
    uint16_t *styles = MarkdownStyles(note, length);
    assert(styles != NULL);
    MarkdownEdit edit;
    assert(MarkdownPrefixEdit(note, styles, length, 3, kHeadingPrefix, &edit));
    assert(edit.start == 0 && edit.end == 2 && edit.length == 0);
    assert(MarkdownToggleTask(note, styles, length, 15, &edit));
    assert(edit.start == 14 && edit.end == 15 && edit.text[0] == 'x');
    assert(!MarkdownToggleTask(note, styles, length, 17, &edit));
    assert(MarkdownPrefixEdit(note, styles, length, 17, kTaskPrefix, &edit));
    assert(edit.start == 13 && edit.end == 17 && edit.length == 0);
    assert(MarkdownPrefixEdit(note, styles, length, 25, kTaskPrefix, &edit));
    assert(edit.start == 24 && edit.end == 24 && edit.length == 4);
    free(styles);

    static const uint16_t links[] = u"[label][ref]\r\r[ref]: https://example.com\r\r`https://example.net`";
    static const uint16_t expected[] = u"https://example.com";
    uint16_t url[64];
    length = sizeof(links) / sizeof(*links) - 1;
    assert(MarkdownLinkAt(links, length, 2, url, 64) == sizeof(expected) / sizeof(*expected) - 1);
    assert(memcmp(url, expected, sizeof(expected) - sizeof(*expected)) == 0);
    assert(MarkdownLinkAt(links, length, length - 3, url, 64) == 0);
    assert(MarkdownLinkAt(links, length, 2, url, 4) == 0);
}

static void CheckDocumentSearch(void)
{
    static const uint16_t text[] = u"aAaA\rAa";
    static const uint16_t needle[] = u"Aa";
    DocumentQuery query = {text, needle, 7, 2, NULL};
    DocumentMatch match = DocumentFind(query, 0, 0);
    assert(match.count == 3 && match.ordinal == 1 && match.offset == 0);
    match = DocumentFind(query, 1, 0);
    assert(match.count == 3 && match.ordinal == 2 && match.offset == 2);
    match = DocumentFind(query, 7, 0);
    assert(match.ordinal == 1 && match.offset == 0);
    match = DocumentFind(query, 5, 1);
    assert(match.ordinal == 2 && match.offset == 2);
    match = DocumentFind(query, 0, 1);
    assert(match.ordinal == 3 && match.offset == 5);
    assert(DocumentNextMatch(query, 3) == 5);
    assert(DocumentNextMatch(query, SIZE_MAX) == query.length);
    assert(DocumentMatchesAt(query, 1)); /* Explicit selections may overlap. */
    assert(!DocumentMatchesAt(query, 6));
    query.queryLength = 0;
    match = DocumentFind(query, 0, 0);
    assert(match.count == 0 && match.ordinal == 0 && match.offset == query.length);
    query = (DocumentQuery){u"Éé", u"é", 2, 1, NULL};
    assert(DocumentNextMatch(query, 0) == 1);
}

static void CheckOutline(void)
{
    static const uint16_t note[] =
        u"# First\r\r```\r# ignored\r```\r\rSecond *heading*\r------\r\r### Third";
    MarkdownHeading *headings;
    unsigned count;
    uint16_t *styles = MarkdownStylesWithOutline(note, sizeof(note) / sizeof(*note) - 1,
                                                 &headings, &count);
    assert(styles != NULL && count == 3);
    assert(headings[0].start == 2 && headings[0].level == 1 && headings[0].end == 7);
    assert(headings[1].level == 2 && note[headings[1].start] == 'S' &&
           note[headings[1].end - 1] == 'g');
    assert(headings[2].level == 3 && note[headings[2].start] == 'T');
    free(headings);
    free(styles);
}

static void CheckSpellingText(void)
{
    static const uint16_t note[] =
        u"# Café **draft**\r[Read](https://example.org) and \x60ignored\x60.\r"
        u"https://example.org <https://example.org>\r\r"
        u"\x60\x60\x60lang\rignored\r\x60\x60\x60\r";
    static const uint16_t expected[] =
        u"  Café   draft  \r Read                       and          .\r"
        u"                                         \r\r"
        u"       \r       \r   \r";
    uint16_t prose[sizeof(note) / sizeof(*note) - 1];
    assert(MarkdownSpellingText(note, sizeof(prose) / sizeof(*prose), prose));
    assert(sizeof(note) == sizeof(expected));
    assert(memcmp(prose, expected, sizeof(prose)) == 0);
}

static void CheckMarkdownPreview(void)
{
    static const uint16_t source[] =
        u"# Title\r\rA **bold** [link](https://example.org) &amp; &#x1F642;"
        u"\rwraps  \rhere.\r\r7. First\r8. Next\r\r- [x] Done\r- [ ] Next\r- Plain"
        u"\r\r```c\r\t# code\r```\r\r"
        u"| Name | Value |\r| --- | ---: |\r| a | b |\r\r"
        u"![Caption](https://example.org/img) <b>text</b>"
        u"\r\r<script>ignored()</script>";
    static const uint16_t expected[] =
        u"Title\r\rA bold link & \U0001f642 wraps\rhere.\r\r"
        u"7.\u00a0First\r8.\u00a0Next\r\r\u00a0Done\r\u00a0Next\r\u00a0Plain\r\r"
        u"    # code\r\r\u2502 Name \u2502 Value\r\u2502 a \u2502 b\r\rCaption text";
    MarkdownPreview preview;
    unsigned length = sizeof(source) / sizeof(*source) - 1;
    assert(MarkdownRender(source, length, 1024, &preview));
    assert(preview.length == sizeof(expected) / sizeof(*expected) - 1);
    assert(memcmp(preview.text, expected, preview.length * sizeof(*preview.text)) == 0);
    assert(preview.styles[0] == (1 | kMarkdownBold));
    assert(preview.styles[9] == kMarkdownBold);
    assert(preview.styles[14] == kMarkdownLink);
    unsigned bullets = 0, tasks = 0, tableCells = 0;
    for(unsigned i = 0; i < preview.length; ++i) {
        if(preview.text[i] == '#')
            assert(preview.styles[i] == kMarkdownCode);
        if((preview.styles[i] & kPreviewTableCell) == kPreviewTableCell) {
            assert(preview.text[i] == 0x2502);
            assert((preview.styles[i] & kMarkdownHeadingMask) ==
                   (tableCells % 2 ? kPreviewAlignRight : kPreviewAlignLeft));
            assert((preview.styles[i] & kMarkdownBold) == (tableCells < 2 ? kMarkdownBold : 0));
            ++tableCells;
        }
        if((preview.styles[i] & (kMarkdownList | kMarkdownMarker)) != kMarkdownList)
            continue;
        assert(i + 1 < preview.length && preview.text[i] == 0x00a0);
        assert(preview.text[i + 1] != 0x00a0 && (preview.styles[i + 1] >> kPreviewIndentShift) == 1);
        if(preview.styles[i] & kMarkdownTask) {
            assert((preview.styles[i] & kMarkdownTaskChecked) ==
                   (tasks == 0 ? kMarkdownTaskChecked : 0));
            ++tasks;
        } else {
            ++bullets;
        }
    }
    assert(bullets == 1 && tasks == 2 && tableCells == 4);
    free(preview.text);
    free(preview.styles);
    assert(!MarkdownRender(source, length, 16, &preview));
    assert(preview.length == 0 && preview.text == NULL && preview.styles == NULL);
    assert(MarkdownRender(NULL, 0, 0, &preview) && preview.length == 0);

    static const uint16_t quoted[] = u"> Quoted  \r> Again\r\rNormal";
    static const uint16_t quoteText[] = u"Quoted\rAgain\r\rNormal";
    assert(MarkdownRender(quoted, sizeof(quoted) / sizeof(*quoted) - 1, 1024, &preview));
    assert(preview.length == sizeof(quoteText) / sizeof(*quoteText) - 1);
    assert(memcmp(preview.text, quoteText, preview.length * sizeof(*preview.text)) == 0);
    assert(preview.styles[0] == ((1 << kPreviewIndentShift) | kMarkdownItalic | kPreviewQuote));
    assert(preview.styles[7] == preview.styles[0]);
    assert(preview.styles[14] == 0);
    free(preview.text);
    free(preview.styles);

    static const uint16_t lastTask[] = u"- [x] Last";
    assert(MarkdownRender(lastTask, sizeof(lastTask) / sizeof(*lastTask) - 1, 1024, &preview));
    assert(preview.length == 5 && preview.text[4] == 't');
    free(preview.text);
    free(preview.styles);
}

static void CheckClassicSpellingWords(void)
{
    static const uint16_t text[] = u"‘Don’t’ café abc123 a_b русский alpha—beta 2026";
    static const char *words[] = {"Don't", "caf\xe9", "alpha", "beta"};
    static const unsigned starts[] = {1, 8, 32, 38};
    unsigned offset = 0, start;
    char word[kSpellingWordSize];
    for(unsigned i = 0; i < sizeof(words) / sizeof(*words); ++i) {
        assert(ClassicSpellingWord(kSpellingEnglish, text, sizeof(text) / sizeof(*text) - 1,
                                   &offset, &start, word));
        assert(strcmp(word, words[i]) == 0);
        assert(start == starts[i] && offset == start + strlen(word));
    }
    assert(!ClassicSpellingWord(kSpellingEnglish, text, sizeof(text) / sizeof(*text) - 1,
                                &offset, &start, word));
    static const uint16_t russian[] = u"test Ёж—работал";
    offset = 0;
    assert(ClassicSpellingWord(kSpellingRussian, russian, 15, &offset, &start, word));
    assert(start == 5 && offset == 7 && strcmp(word, "\xb3\xd6") == 0);
    assert(ClassicSpellingDecode(kSpellingRussian, (unsigned char)word[0]) == russian[start]);
    assert(ClassicSpellingWord(kSpellingRussian, russian, 15, &offset, &start, word));
    assert(start == 8 && offset == 15 && strcmp(word, "\xd2\xc1\xc2\xcf\xd4\xc1\xcc") == 0);
}

int main(void)
{
    CheckMarkdownActions();
    CheckDocumentSearch();
    CheckOutline();
    CheckSpellingText();
    CheckMarkdownPreview();
    CheckClassicSpellingWords();
    assert(Kind("note.md", 0) == kDocumentMarkdown);
    assert(Kind("NOTE.MARKDOWN", 0) == kDocumentMarkdown);
    assert(Kind("draft.mdown", 0) == kDocumentMarkdown);
    assert(Kind("plain.txt", 0) == kDocumentText);
    assert(Kind("Source.C", 0) == kDocumentText);
    assert(Kind("Read Me", 0x54455854) == kDocumentText);
    assert(Kind("picture.jpg", 0) == kDocumentUnsupported);
    assert(Kind("not-md", 0) == kDocumentUnsupported);
    assert(DocumentNameMatches((const unsigned char *)"Long Note.md", 12,
                               (const unsigned char *)"note", 4));
    assert(!DocumentNameMatches((const unsigned char *)"Long Note.md", 12,
                                (const unsigned char *)"draft", 5));

    static const uint16_t empty[] = u" \t\r\n";
    static const uint16_t prose[] = u"one  two\rthree\tfour";
    static const uint16_t unicode[] = u"na\u00efve caf\u00e9 \u041c\u0430\u0440\u043a\u043e";
    static const uint16_t heading[] = u"# Heading";
    static const uint16_t headingStyles[] = {1, 0, 0, 0, 0, 0, 0, 0, 0};
    static const uint16_t characters[] = u"A\U0001f642\r\u00e9";
    assert(DocumentCharacterCount(characters, 0) == 0);
    assert(DocumentCharacterCount(characters, sizeof(characters) / sizeof(*characters) - 1) == 4);
    assert(DocumentWordCount(empty, sizeof(empty) / sizeof(*empty) - 1) == 0);
    assert(DocumentWordCount(prose, sizeof(prose) / sizeof(*prose) - 1) == 4);
    assert(DocumentWordCount(unicode, sizeof(unicode) / sizeof(*unicode) - 1) == 3);
    assert(DocumentWordCountStyled(heading, headingStyles,
                                   sizeof(heading) / sizeof(*heading) - 1, 1) == 1);
    return 0;
}
