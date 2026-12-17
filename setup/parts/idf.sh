# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# ESP-IDF for the gateway host: the release, shallow, and its tools for
# the classic ESP32 only, with its own cmake and ninja; nanopb's
# generator and the protobuf compiler in its Python (no protoc on the
# host).

idf_dir() { printf '%s\n' "$ONRP_SDK_DIR/esp-idf/$IDF_VERSION"; }
idf_want() {
	printf '%s\n' "$IDF_VERSION esp32 python $PYTHON_VERSION" \
		"nanopb $NANOPB_VERSION grpcio-tools $GRPCIO_TOOLS_VERSION"
}

idf_install() {
	local d
	d=$(idf_dir)
	if [ ! -d "$d/.git" ]; then
		say "clone ESP-IDF $IDF_VERSION"
		git clone -q --depth 1 --branch "$IDF_VERSION" --recursive --shallow-submodules \
			-j 8 https://github.com/espressif/esp-idf.git "$d"
	fi
	export IDF_TOOLS_PATH=$ONRP_SDK_DIR/espressif
	"$d/install.sh" esp32
	python3 "$d/tools/idf_tools.py" install cmake ninja
	# The Python env of this ESP-IDF (major.minor): an older one stays beside it.
	local env mm
	mm=$(echo "${IDF_VERSION#v}" | cut -d. -f1,2)
	env=$IDF_TOOLS_PATH/python_env/idf${mm}_py${PYTHON_VERSION}_env
	"$env/bin/python" -m pip install -q --disable-pip-version-check \
		"nanopb==$NANOPB_VERSION" "grpcio-tools==$GRPCIO_TOOLS_VERSION"
}
