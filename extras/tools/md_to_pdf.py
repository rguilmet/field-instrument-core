#!/usr/bin/env python3
"""
md_to_pdf.py - Shared Markdown-to-PDF exporter for Field_Instrument_Core repos.

Fixes xhtml2pdf local image path decoding, scales percentage image widths,
optionally rewrites relative links against a GitHub repository base URL,
and supports exporting into a gitignored output directory.
"""

import argparse
import os
import re
import sys
import urllib.parse

import markdown
from xhtml2pdf import pisa

__filename__ = os.path.basename(__file__)
__version__ = "v1.0.0"


def preprocess_markdown(text):
    lines = text.split("\n")
    processed_lines = []
    list_pattern = re.compile(r"^\s*([-*]|\d+\.)\s")

    for i, line in enumerate(lines):
        if list_pattern.match(line):
            if (
                i > 0
                and lines[i - 1].strip() != ""
                and not list_pattern.match(lines[i - 1])
                and not lines[i - 1].startswith("#")
            ):
                processed_lines.append("")
        processed_lines.append(line)

    return "\n".join(processed_lines)


def convert_md_to_pdf(md_file, pdf_file, paper_size="letter", repo_url=""):
    with open(md_file, "r", encoding="utf-8") as f:
        text = f.read()

    text = preprocess_markdown(text)
    html_content = markdown.markdown(text, extensions=["tables", "fenced_code", "sane_lists"])
    md_dir = os.path.dirname(os.path.abspath(md_file))

    # 1. Decode URL-encoded local image paths relative to the source markdown directory
    def decode_src(match):
        full_tag = match.group(0)
        src_url = match.group(1)
        if src_url.startswith("http://") or src_url.startswith("https://") or src_url.startswith("data:"):
            return full_tag
        decoded_url = urllib.parse.unquote(src_url)
        absolute_path = os.path.abspath(os.path.join(md_dir, decoded_url)).replace("\\", "/")
        return full_tag.replace(src_url, absolute_path)

    html_content = re.sub(r'src="([^"]+)"', decode_src, html_content)

    # 2. Convert percentage widths to pixel approximations (~500 px printable width)
    def scale_width(match):
        percent = int(match.group(1))
        pixel_width = int((percent / 100.0) * 500)
        return f'width="{pixel_width}"'

    html_content = re.sub(r'width="(\d+)%"', scale_width, html_content)

    # 3. Optionally rewrite relative href links to an external repository blob base URL
    if repo_url:
        base = repo_url.rstrip("/") + "/"

        def fix_relative_links(match):
            full_tag = match.group(0)
            href = match.group(1)
            if href.startswith("http") or href.startswith("#") or href.startswith("mailto:"):
                return full_tag
            return full_tag.replace(href, base + href.lstrip("./"))

        html_content = re.sub(r'href="([^"]+)"', fix_relative_links, html_content)

    html_template = f"""
    <html>
    <head>
    <style>
        @page {{ size: {paper_size} portrait; margin: 2cm; }}
        body {{ font-family: Helvetica, Arial, sans-serif; font-size: 11pt; line-height: 1.5; color: #333; }}
        h1, h2, h3 {{ color: #2c3e50; }}
        h1 {{ border-bottom: 2px solid #ecf0f1; padding-bottom: 5px; }}
        h2 {{ border-bottom: 1px solid #ecf0f1; padding-bottom: 3px; margin-top: 20px; }}
        a {{ color: #2980b9; text-decoration: none; border-bottom: 1px solid #2980b9; }}
        table {{ width: 100%; border-collapse: collapse; margin: 15px 0; }}
        th, td {{ border: 1px solid #bdc3c7; padding: 8px; text-align: left; }}
        th {{ background-color: #ecf0f1; }}
        code {{ background-color: #f8f9fa; padding: 2px 4px; border-radius: 4px; font-family: monospace; font-size: 9pt; }}
        pre {{ background-color: #f8f9fa; padding: 10px; border-radius: 4px; font-family: monospace; font-size: 9pt; border: 1px solid #e9ecef; white-space: pre-wrap; }}
        blockquote {{ border-left: 4px solid #3498db; margin: 0; padding-left: 15px; color: #555; background-color: #f4f6f7; padding: 10px; }}
        li {{ margin-bottom: 5px; }}
        ul, ol {{ margin-top: 5px; margin-bottom: 5px; }}
    </style>
    </head>
    <body>
    {html_content}
    </body>
    </html>
    """

    out_parent = os.path.dirname(os.path.abspath(pdf_file))
    if out_parent and not os.path.exists(out_parent):
        os.makedirs(out_parent, exist_ok=True)

    with open(pdf_file, "w+b") as result_file:
        pisa_status = pisa.CreatePDF(html_template, dest=result_file)

    if pisa_status.err:
        print(f"Error converting to PDF: {pisa_status.err}")
        return False

    print(f"Successfully created {pdf_file}")
    return True


def main():
    print(f"=== {__filename__} {__version__} ===")
    parser = argparse.ArgumentParser(description="Convert Markdown to PDF using xhtml2pdf.")
    parser.add_argument("input", help="Input markdown file")
    parser.add_argument("output", nargs="?", default=None, help="Output PDF path (optional when --out-dir is used)")
    parser.add_argument("--out-dir", default=None, help="Output directory (uses <stem>.pdf when output omitted)")
    parser.add_argument("--size", default="letter", help="Target paper size (letter, a4, legal). Default: letter")
    parser.add_argument("--repo-url", default="", help="Optional base GitHub blob URL for rewriting relative links")
    args = parser.parse_args()

    pdf_path = args.output
    if not pdf_path:
        stem = os.path.splitext(os.path.basename(args.input))[0] + ".pdf"
        out_dir = args.out_dir if args.out_dir else os.path.dirname(os.path.abspath(args.input))
        pdf_path = os.path.join(out_dir, stem)
    elif args.out_dir and not os.path.isabs(pdf_path) and os.path.dirname(pdf_path) == "":
        pdf_path = os.path.join(args.out_dir, pdf_path)

    ok = convert_md_to_pdf(args.input, pdf_path, args.size, args.repo_url)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
