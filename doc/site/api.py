#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
"""The API pages from the public headers (`make -C doc api`): doc/node/api.org
for an app on a node, doc/gateway/sink-api.org for a gateway's radio.

A documentation comment (slash, two stars) before a declaration is its entry:
its text, then @param <name>, @return, @retval <code>, @note. A comment with
only "@name <title>" starts a section. A struct's or enum's members take a
comment before them, or one after them that starts with "<". Lines that
start with "- " in a description are a list. @opaque: a
struct whose fields are not the API's. A declaration without such a comment
is not in the API. Words in `backticks` are code; one that names another
entry links to it. Python's standard library only.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
INC = ROOT / "firmware/stack/include/onrp"
# The header an app includes for what a file declares.
INCLUDE = {"node_types.h": "node.h", "node_cfg.h": "node.h", "node_net.h": "sink.h",
           "ota_msg.h": "sink.h", "ota_store.h": "sink.h",
           "ota_evt.h": "node.h"}

PAGES = [{
    "out": "doc/node/api.org",
    "title": "Node API",
    "headers": ["node_zephyr.h", "node_cfg.h", "node.h", "ota_evt.h", "node_join.h",
                "node_id.h", "node_types.h"],
    "intro": """What an app on a node calls, and what the node calls in the app. An app
includes =<onrp/node.h>= and, on Zephyr, =<onrp/node_zephyr.h>=; joining is
=<onrp/node_join.h>=, the device's identity =<onrp/node_id.h>=. How to use
it, with examples: [[file:guide.org][Using the node]].

Every function takes the node, =struct onrp_node *n=, and returns 0 or a
negative errno unless its entry says otherwise. Each section starts with
the list of its entries.
""",
}, {
    "out": "doc/gateway/sink-api.org",
    "title": "Sink API",
    "headers": ["sink.h", "ota_msg.h", "ota_store.h", "node_net.h"],
    "intro": """What only a gateway's radio calls: =<onrp/sink.h>=. The sink is the root of
a network. It is a node set up with the role =ONRP_NODE_ROLE_SINK=: it is
set up, started and sends as every node does
([[file:../node/api.org][Node API]]); these functions come on top. You need
them only to build a gateway's radio of your own:
[[file:guide.org][Running a gateway]] uses the one in the repository.

The sink sends a message to one node with =onrp_node_send()=: =to= is the
node's Long RD ID, the =from= of the node's own messages. With QoS 0 a
node the sink knows no way to returns =-EAGAIN=; with QoS 1 the message
waits for it.

The network's settings by name, their first values and their ranges:
[[file:../stack/settings.org][The settings file]].
""",
}]

DOC = re.compile(r"/\*\*(?!<)(.*?)\*/", re.S)


def clean(comment):
    """The text of a comment: no stars, no indentation."""
    lines = [re.sub(r"^\s*\*? ?", "", ln).rstrip() for ln in comment.strip("\n").split("\n")]
    return "\n".join(lines).strip()


def parse_doc(comment):
    """A comment as its description and its tags, in order."""
    desc, tags, cur = [], [], None
    for ln in clean(comment).split("\n"):
        m = re.match(r"@(\w+)\s*(.*)", ln)
        if m:
            cur = [m.group(1), m.group(2)]
            tags.append(cur)
        elif cur is not None and ln.strip():
            cur[1] += " " + ln.strip()
        elif cur is not None:
            cur = None
        else:
            desc.append(ln)
    return "\n".join(desc).strip(), tags


def join_lines(text):
    """Paragraphs, each on one line; a list ("- " lines) one line per item."""
    out = []
    for p in re.split(r"\n\s*\n", text):
        if p.lstrip().startswith("- "):
            items = re.split(r"(?m)^\s*- ", p)[1:]
            out.append("\n".join("- " + re.sub(r"\s+", " ", i).strip() for i in items))
        elif p.strip():
            out.append(re.sub(r"\s+", " ", p).strip())
    return out


def decl_after(src, pos):
    """The declaration that follows a comment: its kind, name, text and end."""
    m = re.compile(r"(?:\s|#if[^\n]*\n|#else[^\n]*\n)*").match(src, pos)
    start = m.end()
    if src.startswith("#define", start):
        end = src.index("\n", start)
        line = src[start:end]
        return "macro", line.split()[1].split("(")[0], line, end
    head = re.compile(r"(struct|enum)\s+(\w+)\s*\{").match(src, start)
    if head:
        depth, i = 0, head.end() - 1
        while True:
            depth += {"{": 1, "}": -1}.get(src[i], 0)
            if depth == 0:
                break
            i += 1
        end = src.index(";", i) + 1
        return head.group(1), head.group(2), src[start:end], end
    end = src.index(";", start) + 1
    text = src[start:end]
    name = re.search(r"(\w+)\s*\(", text)
    return "function", name.group(1), text, end


def members(body):
    """A struct's or enum's members with their comments. A member ends at a
    ";" or "," outside brackets: a hook's parameters stay with it."""
    out, pending, buf, depth, i = [], None, [], 0, 0

    def flush():
        nonlocal pending
        decl = re.sub(r"\s+", " ", "".join(buf)).strip()
        buf.clear()
        if decl:
            out.append([decl, pending or ""])
            pending = None

    while i < len(body):
        if body.startswith("/*", i):
            end = body.index("*/", i)
            if body.startswith("/**<", i):
                if buf and "".join(buf).strip():
                    flush()  # an enum's last value: no comma before its comment
                if out:
                    out[-1][1] = clean(body[i + 4:end])
            elif body.startswith("/**", i):
                pending = clean(body[i + 3:end])
            i = end + 2
            continue
        ch = body[i]
        depth += {"(": 1, "{": 1, ")": -1, "}": -1}.get(ch, 0)
        if ch in ";," and depth == 0:
            flush()
        else:
            buf.append(ch)
        i += 1
    flush()
    return out


def code(text):
    """A declaration as it is shown: no comments, spaces for tabs."""
    text = re.sub(r"\s*/\*.*?\*/", "", text, flags=re.S)
    lines = [ln.rstrip().replace("\t", "    ") for ln in text.split("\n") if ln.strip()]
    if "{" not in text:  # a prototype over several lines: the rest four spaces in
        lines = lines[:1] + ["    " + ln.strip() for ln in lines[1:]]
    return "\n".join(lines)


def read(headers):
    """Every section with its entries, in the headers' order."""
    sections, cur = [], None
    for h in headers:
        src = (INC / h).read_text()
        done = 0  # the end of the last declaration: comments in it are its members'
        for m in DOC.finditer(src):
            if m.start() < done:
                continue
            desc, tags = parse_doc(m.group(1))
            names = [t for t in tags if t[0] == "name"]
            if names and not desc:  # a title seen before: that section goes on
                same = [s for s in sections if s["title"] == names[0][1]]
                cur = same[0] if same else {"title": names[0][1], "entries": []}
                if not same:
                    sections.append(cur)
                continue
            if cur is None:
                sys.exit(f"{h}: an entry before the first @name section")
            kind, name, text, done = decl_after(src, m.end())
            title = {"function": f"{name}()", "macro": name}.get(kind, f"{kind} {name}")
            opaque = [t[1] for t in tags if t[0] == "opaque"]
            body = text[text.index("{") + 1:text.rindex("}")] if kind in ("struct", "enum") else ""
            cur["entries"].append({
                "kind": kind, "name": name, "title": title, "desc": desc, "tags": tags,
                "header": INCLUDE.get(h, h),
                "code": f"struct {name};" if opaque else code(text),
                "opaque": opaque[0] if opaque else "",
                "members": [] if opaque else members(body),
            })
    return sections


def main():
    for page in PAGES:
        write(page)


def write(page):
    sections = read(page["headers"])
    out_file = ROOT / page["out"]
    titles = {e["title"] for s in sections for e in s["entries"]}

    def fmt(text):
        """`code` as Org verbatim; a name of another entry as a link to it."""
        def one(m):
            w = m.group(1)
            return f"[[*{w}][{w}]]" if w in titles else f"={w}="
        return re.sub(r"`([^`]+)`", one, text)

    def brief(desc):
        first = join_lines(desc)[0] if desc else ""
        return re.split(r"(?<=\.) ", first)[0]

    out = ["#+OPTIONS: ^:{}",
           "# Made by doc/site/api.py from the headers in firmware/stack/include/onrp/",
           "# (make -C doc api): change the comments there, not this file.",
           f"* {page['title']}", page["intro"]]
    for s in sections:
        out += [f"** {s['title']}"]
        out += [f"- [[*{e['title']}][{e['title']}]] :: {fmt(brief(e['desc']))}" for e in s["entries"]]
        out.append("")
        for e in s["entries"]:
            out += [f"*** {e['title']}", "#+begin_src c", e["code"], "#+end_src"]
            out += [fmt(p) + "\n" for p in join_lines(e["desc"])]
            if e["opaque"]:
                out.append(fmt(e["opaque"]) + "\n")
            items = []
            label = {"struct": "Fields", "enum": "Values"}.get(e["kind"])
            if e["members"]:
                items.append(f"- {label} ::")
                items += [f"  - ={d}= :: {fmt(re.sub(chr(10), ' ', t)) or '—'}" for d, t in e["members"]]
            params = [t[1].split(None, 1) for t in e["tags"] if t[0] == "param"]
            if params:
                items.append("- Parameters ::")
                items += [f"  - ={p[0]}= :: {fmt(p[1]) if len(p) > 1 else '—'}" for p in params]
            ret = [t[1] for t in e["tags"] if t[0] == "return"]
            retvals = [t[1].split(None, 1) for t in e["tags"] if t[0] == "retval"]
            if ret or retvals:
                items.append(f"- Returns :: {fmt(ret[0]) if ret else ''}".rstrip())
                items += [f"  - ={r[0]}= :: {fmt(r[1])}" for r in retvals]
            items += [f"- Note :: {fmt(t[1])}" for t in e["tags"] if t[0] == "note"]
            items.append(f"- Header :: =<onrp/{e['header']}>=")
            out += items + [""]
    out_file.write_text("\n".join(out).rstrip("\n") + "\n")
    n = sum(len(s["entries"]) for s in sections)
    print(f"api: {n} entries in {len(sections)} sections -> {page['out']}")


if __name__ == "__main__":
    main()
