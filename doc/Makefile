# SPDX-License-Identifier: Apache-2.0
#
# The documents are Org (Emacs). `make html` turns every one into a
# readable HTML page in build/html/ — for a browser, and for the cloud to
# serve. Needs pandoc 3.
#
#   make html    build/html/<path>.html, index.html from README.org
#   make api     node/api.org and gateway/sink-api.org from the headers
#                (html does it too)
#   make clean

ORG  := $(shell git ls-files '*.org' '**/*.org' 2>/dev/null || find . -name '*.org' -not -path './private/*')
OUT  := build/html
HTML := $(patsubst %.org,$(OUT)/%.html,$(ORG))
# The pictures the documents show, beside their pages.
IMG  := $(shell git ls-files '*.jpeg' '*.jpg' '*.png' '*.svg' 2>/dev/null)

.PHONY: html api clean

# The API pages are made from the headers' documentation comments
# (site/api.py; Python's standard library only).
API_H := $(wildcard ../firmware/stack/include/onrp/node*.h) ../firmware/stack/include/onrp/sink.h
api node/api.org gateway/sink-api.org &: site/api.py $(API_H)
	python3 site/api.py

html: $(HTML) $(OUT)/index.html $(addprefix $(OUT)/,$(IMG))

$(OUT)/index.html: $(OUT)/README.html
	cp $< $@

$(OUT)/%.html: %.org site/page.html site/links.lua
	@mkdir -p $(dir $@)
	pandoc -f org -t html5 --standalone --template=site/page.html \
		--lua-filter=site/links.lua --toc --toc-depth=3 \
		-V root=$(shell echo $* | sed -E 's#[^/]+$$##; s#[^/]+/#../#g') -o $@ $<

$(addprefix $(OUT)/,$(IMG)): $(OUT)/%: %
	@mkdir -p $(dir $@)
	cp $< $@

clean:
	rm -rf build
