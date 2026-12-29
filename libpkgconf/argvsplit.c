/*
 * argvsplit.c
 * argv_split() routine
 *
 * SPDX-License-Identifier: pkgconf
 *
 * Copyright (c) 2012, 2017 pkgconf authors (see AUTHORS).
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * This software is provided 'as is' and without any warranty, express or
 * implied.  In no event shall the authors be liable for any damages arising
 * from the use of this software.
 */

#include <libpkgconf/stdinc.h>
#include <libpkgconf/libpkgconf.h>

/*
 * !doc
 *
 * libpkgconf `argvsplit` module
 * =============================
 *
 * This is a lowlevel module which provides parsing of strings into argument vectors,
 * similar to what a shell would do.
 */

/*
 * !doc
 *
 * .. c:function:: void pkgconf_argv_free(char **argv)
 *
 *    Frees an argument vector.
 *
 *    :param char** argv: The argument vector to free.
 *    :return: nothing
 */
void
pkgconf_argv_free(char **argv)
{
	if (argv == NULL)
		return;

	free(argv[0]);
	free(argv);
}

/*
 * Walk `src`, breaking it at whitespace which is neither quoted nor escaped.
 *
 * When `raw` is set, preserve quoting for the pass after expansion.  Protect
 * literal dollars from expansion and literal backslashes from being taken
 * for escapes introduced by expansion.
 */
static int
argv_split(const char *src, int *argc, char ***argv, bool raw)
{
	/* allow for doubling each byte when splitting raw input */
	char *buf = calloc(strlen(src) + 1, raw ? 2 : 1);
	if (buf == NULL)
		return -1;

	const char *src_iter;
	char *dst_iter;
	int argc_count = 0;
	int argv_size = 5;
	char quote = 0;
	bool escaped = false;
	bool quoted_word = false;

	src_iter = src;
	dst_iter = buf;

	*argv = calloc(argv_size, sizeof (void *));
	if (*argv == NULL)
	{
		free(buf);
		return -1;
	}

	(*argv)[argc_count] = dst_iter;

	while (*src_iter)
	{
		/* escape a literal $ as $$ for pkgconf_bytecode_compile() */
		if (raw && *src_iter == '$' && (escaped || quote == '\''))
			*dst_iter++ = '$';

		if (escaped)
		{
			/* POSIX: only \CHAR is special inside a double quote if CHAR is {$, `, ", \, newline}. */
			/* double the literal backslash in "\ " so we keep it when
			 * unescaping spaces in e.g. ${pcfiledir} on the second pass
			 */
			if (quote == '"' && *src_iter == ' ' && raw)
				*dst_iter++ = '\\';
			else if (quote == '"' && !raw && !strchr("$`\"\\ \n", *src_iter))
				*dst_iter++ = '\\';

			if (raw || *src_iter != '\n')
				*dst_iter++ = *src_iter;

			escaped = false;
		}
		else if (quote)
		{
			if (*src_iter == quote)
			{
				quote = 0;

				if (raw)
					*dst_iter++ = *src_iter;
			}
			else if (*src_iter == '\\' && quote != '\'')
			{
				escaped = true;

				if (raw)
					*dst_iter++ = *src_iter;
			}
			else
				*dst_iter++ = *src_iter;
		}
		else if (isspace((unsigned char)*src_iter))
		{
			/* an empty quoted string is still an argument */
			if (quoted_word || dst_iter != (*argv)[argc_count])
			{
				quoted_word = false;
				argc_count++, dst_iter++;

				if (argc_count == argv_size)
				{
					char **new_argv;

					argv_size += 5;
					new_argv = pkgconf_reallocarray(*argv, argv_size, sizeof(void *));
					if (new_argv == NULL)
					{
						free(*argv);
						free(buf);
						*argv = NULL;
						return -1;
					}

					*argv = new_argv;
				}

				(*argv)[argc_count] = dst_iter;
			}
		}
		else switch(*src_iter)
		{
			case '\\':
				escaped = true;

				if (raw)
					*dst_iter++ = *src_iter;
				break;

			case '\"':
			case '\'':
				quote = *src_iter;
				quoted_word = true;

				if (raw)
					*dst_iter++ = *src_iter;
				break;

			default:
				*dst_iter++ = *src_iter;
				break;
		}

		src_iter++;
	}

	if (escaped || quote)
	{
		free(*argv);
		free(buf);
		*argv = NULL;
		return -1;
	}

	if (quoted_word || dst_iter != (*argv)[argc_count])
	{
		argc_count++;
	}

	*argc = argc_count;
	return 0;
}

/*
 * !doc
 *
 * .. c:function:: int pkgconf_argv_split(const char *src, int *argc, char ***argv)
 *
 *    Splits expanded text into an argument vector, consuming shell quoting
 *    and backslash escapes. An escaped space in an expansion represents a
 *    space even inside double quotes.
 *
 *    :param char*   src: The string to split.
 *    :param int*    argc: A pointer to an integer to store the argument count.
 *    :param char*** argv: A pointer to a pointer for an argument vector.
 *    :return: 0 on success, -1 on error.
 *    :rtype: int
 */
int
pkgconf_argv_split(const char *src, int *argc, char ***argv)
{
	return argv_split(src, argc, argv, false);
}

/*
 * !doc
 *
 * .. c:function:: int pkgconf_argv_split_raw(const char *src, int *argc, char ***argv)
 *
 *    Splits a string into an argument vector for expansion. Quoting is
 *    retained and literal dollars and backslashes are protected as needed.
 *
 *    This is for input which still has to be expanded.  Consuming the quoting
 *    here would consume only what the input itself spells, leaving whatever a
 *    variable substitutes into it unconsumed, so it is left for a second pass
 *    over the finished text.
 *
 *    :param char*   src: The string to split.
 *    :param int*    argc: A pointer to an integer to store the argument count.
 *    :param char*** argv: A pointer to a pointer for an argument vector.
 *    :return: 0 on success, -1 on error.
 *    :rtype: int
 */
int
pkgconf_argv_split_raw(const char *src, int *argc, char ***argv)
{
	return argv_split(src, argc, argv, true);
}
