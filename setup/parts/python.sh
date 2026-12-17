# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Python: uv (one file) and the Python it fetches. Every other part runs
# with it; the host's Python is never used.

python_dir() { printf '%s\n' "$ONRP_SDK_DIR/python"; }
python_want() { printf '%s\n' "uv $UV_VERSION python $PYTHON_VERSION"; }

python_install() {
	local a py
	a=$(fetch "https://github.com/astral-sh/uv/releases/download/$UV_VERSION/uv-$UV_TRIPLE.tar.gz" \
		"uv-$UV_VERSION-$UV_TRIPLE.tar.gz")
	mkdir -p "$ONRP_SDK_DIR/bin"
	tar -xzf "$a" -C "$ONRP_SDK_DIR/bin" --strip-components=1
	uv python install "$PYTHON_VERSION"
	py=$(uv python find "$PYTHON_VERSION")
	ln -sfn "$py" "$ONRP_SDK_DIR/bin/python3"
	ln -sfn "$py" "$ONRP_SDK_DIR/bin/python"
}
