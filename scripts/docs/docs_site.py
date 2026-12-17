"""Keep the site's paths aligned with the repository's existing Markdown."""

from html.parser import HTMLParser
from pathlib import Path

from mkdocs.config.defaults import MkDocsConfig
from mkdocs.structure.files import File, Files
from mkdocs.structure.pages import Page


def on_files(files: Files, config: MkDocsConfig) -> Files:
    root = str(Path(__file__).resolve().parents[2])
    result = Files([])
    for source in files:
        if source.src_dir == config.docs_dir:
            result.append(
                File(
                    "docs/" + source.src_uri,
                    root,
                    config.site_dir,
                    config.use_directory_urls,
                    inclusion=source.inclusion,
                )
            )
        else:
            result.append(source)
    for name in (
        "README.md",
        "CONTRIBUTING.md",
        "CHANGELOG.md",
        "SECURITY.md",
        "CODE_OF_CONDUCT.md",
        "LICENSE",
        "lib/config/README.md",
        "lib/config/docs/ImageFormat.md",
        "lib/serialize/README.md",
    ):
        result.append(File(name, root, config.site_dir, config.use_directory_urls))
    return result


class _RenderedAnchors(HTMLParser):
    def __init__(self):
        super().__init__()
        self.ids: set[str] = set()

    def handle_starttag(self, tag, attrs):
        for key, value in attrs:
            if value and (key == "id" or (tag == "a" and key == "name")):
                self.ids.add(value)


def on_page_content(html: str, page: Page, **_kwargs) -> None:
    # MkDocs 1.6 can miss inline raw HTML anchors during Markdown parsing.
    # The rendered page is authoritative; escaped examples are not anchors.
    if page.present_anchor_ids is not None:
        anchors = _RenderedAnchors()
        anchors.feed(html)
        anchors.close()
        page.present_anchor_ids.update(anchors.ids)
