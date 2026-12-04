-- SPDX-License-Identifier: Apache-2.0
-- Org documents to HTML pages (doc/Makefile): links between documents
-- point to the pages; the first heading names the page.

function Link(l)
  if not l.target:match("^%a+://") then
    l.target = l.target:gsub("^file:", ""):gsub("%.org$", ".html"):gsub("%.org#", ".html#")
  end
  return l
end

function Pandoc(doc)
  for _, b in ipairs(doc.blocks) do
    if b.t == "Header" and b.level == 1 then
      doc.meta.pagetitle = pandoc.utils.stringify(b.content)
      break
    end
  end
  return doc
end
