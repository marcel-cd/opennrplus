-- SPDX-License-Identifier: Apache-2.0
-- Org documents to HTML pages (doc/Makefile): links between documents
-- point to the pages; a link to a heading by its title ([[*Heading]], or
-- [[file:x.org::*Heading]] in another document) points to that heading;
-- the first heading names the page.

-- The folder of the document, as pandoc was given it: "getting-started/".
local HERE = PANDOC_STATE.input_files[1]:match("^(.*/)") or ""

-- The identifier pandoc gives the heading of that title in another
-- document: its page is made from the same text.
local function heading_id(path, title)
  local f = io.open(HERE .. path, "r")
  if not f then
    error("no document " .. path .. " for a link to its heading '" .. title .. "'")
  end
  local text = f:read("a")
  f:close()
  local id
  pandoc.read(text, "org"):walk({Header = function(h)
    if not id and pandoc.utils.stringify(h.content) == title then
      id = h.identifier
    end
  end})
  if not id then
    error("no heading '" .. title .. "' in " .. path)
  end
  return id
end

function Link(l)
  if not l.target:match("^%a+://") then
    local t = l.target:gsub("^file:", "")
    local path, title = t:match("^(.-%.org)::%*(.+)$")
    if path then
      t = path .. "#" .. heading_id(path, title)
    end
    l.target = t:gsub("%.org$", ".html"):gsub("%.org#", ".html#")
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
