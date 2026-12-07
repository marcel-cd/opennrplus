// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator from the command line: the commands of a scenario file
 * (or of standard input), one per line; the events to standard output.
 *
 *   onrp-sim scenarios/line5.sim
 *   echo "state" | onrp-sim scenarios/hall30.sim -
 */

#include <stdio.h>
#include <string.h>

#include "sim_engine.h"

static int feed(FILE *f)
{
	char line[160];
	int bad = 0;

	while (fgets(line, sizeof(line), f) != NULL) {
		bad += eng_exec(line) != 0;
		fputs(eng_out(), stdout);
	}
	return bad;
}

int main(int argc, char **argv)
{
	int bad = 0;

	if (argc < 2) {
		return feed(stdin) ? 1 : 0;
	}
	for (int i = 1; i < argc; i++) {
		FILE *f = strcmp(argv[i], "-") == 0 ? stdin : fopen(argv[i], "r");

		if (f == NULL) {
			fprintf(stderr, "onrp-sim: cannot read %s\n", argv[i]);
			return 2;
		}
		bad += feed(f);
		if (f != stdin) {
			fclose(f);
		}
	}
	return bad ? 1 : 0;
}
