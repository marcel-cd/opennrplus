-- SPDX-License-Identifier: Apache-2.0
-- Org documents to HTML pages (doc/Makefile): links between documents
-- point to the pages; a link to a heading by its title ([[*Heading]])
-- points to that heading; the first heading names the page.

function Link(l)
  if not l.target:match("^%a+://") then
    l.target = l.target:gsub("^file:", ""):gsub("%.org$", ".html"):gsub("%.org#", ".html#")
  end
  return l
end

-- Pandoc leaves [[*Heading]] a "spurious link": a link to the heading of
-- that title in the same document, its text the title or the one given.
local function heading_links(doc)
  local ids = {}
  doc:walk({Header = function(h) ids[pandoc.utils.stringify(h.content)] = h.identifier end})
  return doc:walk({Span = function(s)
    local t = s.attributes.target
    if not s.classes:includes("spurious-link") or not t or t:sub(1, 1) ~= "*" then
      return nil
    end
    local id = ids[t:sub(2)]
    if not id then
      return nil
    end
    local content = s.content
    if #content == 1 and content[1].t == "Emph" then
      content = content[1].content
    end
    if pandoc.utils.stringify(content) == t then
      content = pandoc.Inlines(t:sub(2))
    end
    return pandoc.Link(content, "#" .. id)
  end})
end

function Pandoc(doc)
  for _, b in ipairs(doc.blocks) do
    if b.t == "Header" and b.level == 1 then
      doc.meta.pagetitle = pandoc.utils.stringify(b.content)
      break
    end
  end
  return heading_links(doc)
end
