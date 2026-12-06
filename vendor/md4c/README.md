Vendored from [MD4C v0.6.0](https://github.com/mity/md4c/tree/v0.6.0),
commit `7fc1815a5eeba2af7d6120a76202bf59f3b6e6e4`. The license is in
[LICENSE.md](LICENSE.md).

The local changes make the existing UTF-16 path work with C11 types and
literals outside Windows, and report source ranges for recognized Markdown
delimiters that the renderer API normally omits. Linewren uses those UTF-16
offsets directly with Apple's ATSUI text engine. The optional
`MD_FLAG_LINEWREN_EDIT_LISTS` flag also keeps an empty nested `- ` at its
parent's content column from being parsed as a Setext heading underline.

The HTML preview builds the standard HTML renderer with the UTF-8 parser.
`MD_HTML_FLAG_LINEWREN_CLASSIC` uses table borders and plain-text task markers
for Apple's HTML 3.2 engine. Links display as underlined text and images
display their alt text in this preview.
