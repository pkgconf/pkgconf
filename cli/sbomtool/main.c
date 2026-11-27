/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 *​ Copyright (c) 2026 The FreeBSD Foundation
 *​
 *​ Portions of this software were developed by
 * Tuukka Pasanen <tuukka.pasanen@ilmi.fi> under sponsorship from
 * the FreeBSD Foundation
 */

#include <string.h>
#include <stdlib.h>
#include <libpkgconf/config.h>
#include <libpkgconf/stdinc.h>
#include <libpkgconf/libpkgconf.h>
#include <libpkgconf/path.h>

#include "getopt_long.h"
#include "serialize.h"
#include "cyclonedx/component.h"
#include "cyclonedx/metadata.h"
#include "cyclonedx/dependencies.h"
#include "cyclonedx/structure.h"
#include "spdx3/structure.h"
#include "spdx3/software.h"
#include "spdx2/structure.h"
#include "spdx2/packages.h"
#include "util.h"

#define PKG_VERSION			(((uint64_t) 1) << 1)
#define PKG_ABOUT			(((uint64_t) 1) << 2)
#define PKG_HELP			(((uint64_t) 1) << 3)

#define SBOMTOOL_URL_DEFAULT "https://github.com/pkgconf/pkgconf"
#define SBOMTOOL_URI_DEFAULT "github.com:pkgconf:pkgconf"
#define SBOMTOOL_LICENSE_DEFAULT "CC0-1.0"

typedef enum
{
	SBOMTOOL_FORMAT_UNKNOWN = -1,
	SBOMTOOL_FORMAT_CYCLONEDX = 1,
	SBOMTOOL_FORMAT_SPDX3,
	SBOMTOOL_FORMAT_SPDX2
} sbomtool_format_t;

static int maximum_traverse_depth = 2000;

static pkgconf_client_t pkg_client;
static uint64_t want_flags;
static FILE *error_msgout = NULL;
static FILE *sbom_out = NULL;
static const char *app_name = "sbomtool";

static const char *
environ_lookup_handler(const pkgconf_client_t *client, const char *key)
{
	(void) client;

	return getenv(key);
}

static bool
error_handler(const char *msg, const pkgconf_client_t *client, void *data)
{
	(void) client;
	(void) data;
	if (!pkgconf_output_file_fmt(error_msgout, "%s", msg))
	{
		pkgconf_error(client, "%s: Could not output error message: %s", app_name, strerror(errno));
		return false;
	}
	return true;
}

static int
version(void)
{
	printf("%s %s\n", app_name, PACKAGE_VERSION);
	return EXIT_SUCCESS;
}

static int
about(void)
{
	printf("%s (%s %s)\n\n", app_name, PACKAGE_NAME, PACKAGE_VERSION);
	printf("SPDX-License-Identifier: BSD-2-Clause\n\n");
	printf("Copyright (c) 2026 The FreeBSD Foundation\n\n");
	printf("Portions of this software were developed by\n");
	printf("Tuukka Pasanen <tuukka.pasanen@ilmi.fi> under sponsorship from\n");
	printf("the FreeBSD Foundation\n\n");
	printf("Report bugs at <%s>.\n", PACKAGE_BUGREPORT);
	return EXIT_SUCCESS;
}

static int
usage(void)
{
	printf("usage: %s [modules]\n", app_name);

	printf("\nOptions:\n");

	printf("  --about                           Print %s version and license to stdout\n", app_name);
	printf("  --agent-name                      Set agent name [default: 'Default']\n");
	printf("  --agent-url                       Set agent URL [default: '%s']\n", SBOMTOOL_URL_DEFAULT);
	printf("  --creation-time                   Use string as creation time (Should be in ISO8601 format) [default: current time]\n");
	printf("  --creation-id                     Change Creation ID in SDPX Lite 3.0.1 [default: _:creationinfo_1]\n");
	printf("  --define-variable=varname=value   define variable global 'varname' as 'value'\n");
	printf("  --enable-tool-name                Add tool name to SBOM");
	printf("  --help                            This message\n");
	printf("  --output FILE                     Output SBOM data to file\n");
	printf("  --sbom-base-id URL                Use string as base of SBOM IDs [default: %s]\n", SBOMTOOL_URL_DEFAULT);
	if (!strncmp(app_name, "sbomtool", 8))
		printf("  --sbom-format URL                 Use SBOM format. Current supported formats cyclonedx, spdx3 and spdx2 [default: cyclonedx]\n");
	printf("  --sbom-license SPDX license id    Use this SPDX license id as SBOM license [default: %s]", SBOMTOOL_LICENSE_DEFAULT);
	printf("  --sbom-version NUM                Use this as SBOM version number. Value must be greater or equal to 1. [default: 1]\n");
	printf("  --use-uri                         Use URIs not URLs as SPDX ID (It will use ':' as separator not '/' character)\n");
	printf("  --version                         Print %s version to stdout\n", app_name);

	return EXIT_SUCCESS;
}

int
main(int argc, char *argv[])
{
	int ret = EXIT_SUCCESS;
	pkgconf_list_t pkgq = PKGCONF_LIST_INITIALIZER;
	unsigned int want_client_flags = PKGCONF_PKG_PKGF_SEARCH_PRIVATE;
	pkgconf_cross_personality_t *personality = pkgconf_cross_personality_default();
	char world_id[] = "virtual:world";
	char world_realname[] = "virtual world package";
	const char *sbom_id_base = SBOMTOOL_URL_DEFAULT;
	bool colon_sep = false;
	bool dash_sep = false;
	pkgconf_pkg_t world =
	{
		.id = world_id,
		.realname = world_realname,
		.flags = PKGCONF_PKG_PROPF_STATIC | PKGCONF_PKG_PROPF_VIRTUAL,
	};
	const char *creation_time = NULL;
	const char *agent_name = NULL;
	const char *agent_url = NULL;
	long sbom_version = 1;
	const char *sbom_license = SBOMTOOL_LICENSE_DEFAULT;
	sbomtool_format_t sbom_format = SBOMTOOL_FORMAT_CYCLONEDX;
	sbomtool_spdx3_document_t spdx_document;
	pkgconfcli_serialize_value_t *sbom_doc = NULL;
	const char *creation_id = NULL;
	bool is_tool = false;
	bool is_license = true;
	bool is_format = false;

	error_msgout = stderr;
	sbom_out = stdout;

	if (!strncmp(pkgconf_path_find_basename(argv[0]), "cdxtool", 7))
	{
		app_name = pkgconf_path_find_basename(argv[0]);
		sbom_format = SBOMTOOL_FORMAT_CYCLONEDX;
		is_format = true;
	}
	else if (!strncmp(pkgconf_path_find_basename(argv[0]), "spdxtool", 7))
	{
		app_name = pkgconf_path_find_basename(argv[0]);
		sbom_format = SBOMTOOL_FORMAT_SPDX3;
		is_format = true;
	}
	else if (!strncmp(pkgconf_path_find_basename(argv[0]), "bomtool", 7))
	{
		app_name = pkgconf_path_find_basename(argv[0]);
		sbom_format = SBOMTOOL_FORMAT_SPDX2;
		is_format = true;
	}
	else if (strncmp(pkgconf_path_find_basename(argv[0]), "sbomtool", 8))
		return EXIT_FAILURE;

	struct pkgconfcli_option options[] =
	{
		{ "about", no_argument, &want_flags, PKG_ABOUT, },
		{ "agent-name", required_argument, NULL, 100, },
		{ "agent-url", required_argument, NULL, 101, },
		{ "creation-time", required_argument, NULL, 102, },
		{ "creation-id", required_argument, NULL, 112, },
		{ "define-variable", required_argument, NULL, 103, },
		{ "disable-license", no_argument, NULL, 104},
		{ "enable-tool-name", no_argument, NULL, 105},
		{ "help", no_argument, &want_flags, PKG_HELP, },
		{ "output", required_argument, NULL, 106, },
		{ "sbom-base-id", required_argument, NULL, 107, },
		{ "spdx-base-id", required_argument, NULL, 107, },
		{ "sbom-format", required_argument, NULL, 108, },
		{ "sbom-license", required_argument, NULL, 109, },
		{ "sbom-version", required_argument, NULL, 110, },
		{ "use-uri", no_argument, NULL, 111, },
		{ "version", no_argument, &want_flags, PKG_VERSION, },
		{ NULL, 0, NULL, 0 }
	};

	while ((ret = pkgconfcli_getopt_long_only(argc, argv, "", options, NULL)) != -1)
	{
		switch (ret)
		{
		case 100:
			agent_name = pkgconfcli_optarg;
			break;
		case 101:
			agent_url = pkgconfcli_optarg;
			break;
		case 102:
			creation_time = pkgconfcli_optarg;
			break;
		case 103:
			pkgconf_tuple_define_global(&pkg_client, pkgconfcli_optarg);
			break;
		case 104:
			is_license = false;
			break;
		case 105:
			is_tool = true;
			break;
		case 106:
			sbom_out = fopen(pkgconfcli_optarg, "w");
			if (sbom_out == NULL)
			{
				pkgconf_output_file_fmt(stderr, "unable to open %s: %s\n", pkgconfcli_optarg, strerror(errno));
				return EXIT_FAILURE;
			}
			break;
		case 107:
			sbom_id_base = pkgconfcli_optarg;
			break;
		case 108:
			if (!is_format)
			{
				if (!strncmp(pkgconfcli_optarg, "cyclonedx", 9))
					sbom_format = SBOMTOOL_FORMAT_CYCLONEDX;
				else if (!strncmp(pkgconfcli_optarg, "spdx3", 5))
					sbom_format = SBOMTOOL_FORMAT_SPDX3;
				else if (!strncmp(pkgconfcli_optarg, "spdx2", 5))
					sbom_format = SBOMTOOL_FORMAT_SPDX2;
				else
				{
					pkgconf_output_file_fmt(stderr, "SBOM output format incorrect '%s'. It can be: cyclonedx", pkgconfcli_optarg);
					return EXIT_FAILURE;
				}
			}
			else
			{
				pkgconf_output_file_fmt(stderr, "Can't set SBOM format! Use 'sbomtool' if you want to use another SBOM format");
				return EXIT_FAILURE;
			}
			break;
		case 109:
			sbom_license = pkgconfcli_optarg;
			break;
		case 110:
			sbom_version = strtol(pkgconfcli_optarg, NULL, 10);
			if (sbom_version < 1)
			{
				pkgconf_output_file_fmt(stderr, "SBOM Version number is less than 1 (Parse number was:  %ld)", sbom_version);
				return EXIT_FAILURE;
			}
			if (errno == EINVAL || errno == ERANGE)
			{
				pkgconf_output_file_fmt(stderr, "SBOM Version number is invalid or too big");
				return EXIT_FAILURE;
			}
			break;
		case 111:
			// If SPDX id base have not been altered use default
			if (!strcmp(sbom_id_base, SBOMTOOL_URL_DEFAULT))
				sbom_id_base = SBOMTOOL_URI_DEFAULT;
			colon_sep = true;
			dash_sep = false;
			break;
		case 112:
			creation_id = pkgconfcli_optarg;
			if (sbom_format == SBOMTOOL_FORMAT_CYCLONEDX)
			{
				pkgconf_output_file_fmt(stderr, "This option only available on SDPX Lite 3.0.1");
				return EXIT_FAILURE;
			}
			break;
		case '?':
		case ':':
			return EXIT_FAILURE;
		default:
			break;
		}
	}

	/* Make sure that all pointers are NULL in start witn memsetting then to 0x00
	 * without this it will crass on free at then end
	 */
	memset(&spdx_document, 0x00, sizeof(sbomtool_spdx3_document_t));

	if (!agent_name)
		agent_name = "Default";

	if (sbom_format == SBOMTOOL_FORMAT_SPDX2)
	{
		sbom_id_base = "SPDXRef";
		colon_sep = false;
		dash_sep = true;
	}

	if (!agent_url)
		agent_url = SBOMTOOL_URL_DEFAULT;

	if (!creation_id)
		creation_id = "_:creationinfo_1";

	pkgconf_client_options_t client_options =
	{
		.error_handler = error_handler,
		.personality = personality,
		.environ_lookup_handler = environ_lookup_handler,
	};
	pkgconf_client_init_with_options(&pkg_client, &client_options);

	/* we have determined what features we want most likely.  in some cases, we override later. */
	pkgconf_client_set_flags(&pkg_client, want_client_flags);

	/* at this point, want_client_flags should be set, so build the dir list */
	pkgconf_client_dir_list_build(&pkg_client, personality);

	if ((want_flags & PKG_ABOUT) == PKG_ABOUT)
		return about();

	if ((want_flags & PKG_VERSION) == PKG_VERSION)
		return version();

	if ((want_flags & PKG_HELP) == PKG_HELP)
		return usage();

	/* Join the remaining arguments into a single query string, as the main
	 * pkgconf CLI does, and let the dependency parser handle module names,
	 * comparison operators and versions.
	 */
	pkgconf_buffer_t queryparams = PKGCONF_BUFFER_INITIALIZER;

	while (pkgconfcli_optind < argc && argv[pkgconfcli_optind] != NULL)
	{
		if ((pkgconf_buffer_len(&queryparams) > 0 &&
		        !pkgconf_buffer_push_byte(&queryparams, ' ')) ||
		        !pkgconf_buffer_append(&queryparams, argv[pkgconfcli_optind]))
		{
			pkgconf_buffer_finalize(&queryparams);
			ret = EXIT_FAILURE;
			goto out;
		}

		pkgconfcli_optind++;
	}

	if (pkgconf_buffer_len(&queryparams) > 0)
		pkgconf_queue_push(&pkgq, pkgconf_buffer_str(&queryparams));

	pkgconf_buffer_finalize(&queryparams);

	if (pkgq.head == NULL)
	{
		pkgconf_output_file_fmt(stderr, "Please specify at least one package name on the command line.\n");
		ret = EXIT_FAILURE;
		goto out;
	}

	if (!pkgconf_queue_solve(&pkg_client, &pkgq, &world, maximum_traverse_depth))
	{
		ret = EXIT_FAILURE;
		goto out;
	}

	sbomtool_util_set_uri_root(&pkg_client, sbom_id_base);
	sbomtool_util_set_uri_separator_colon(&pkg_client, colon_sep);
	sbomtool_util_set_sbom_license(&pkg_client, sbom_license);
	sbomtool_util_set_uri_separator_dash(&pkg_client, dash_sep);

	if (sbom_format == SBOMTOOL_FORMAT_CYCLONEDX)
	{
		sbom_doc = sbomtool_cyclonedx_structure_new(&pkg_client, sbom_version);

		if (!sbomtool_cyclonedx_structure_add_metadata(&pkg_client, sbom_doc, creation_time, agent_name, agent_url, is_tool))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (is_license)
		{
			/* Add serialized license array to metadata */
			if (!sbomtool_cyclonedx_structure_add_license(&pkg_client, sbom_doc))
			{
				ret = EXIT_FAILURE;
				goto out;
			}
		}

		int eflag = pkgconf_pkg_traverse(&pkg_client, &world, sbomtool_cyclonedx_component_add_package, sbom_doc, 2000, 0);

		if (eflag != PKGCONF_PKG_ERRF_OK)
		{
			ret = EXIT_FAILURE;
			goto out;
		}
	}
	else if (sbom_format == SBOMTOOL_FORMAT_SPDX2)
	{
		sbom_doc = sbomtool_spdx2_structure_new(&pkg_client, agent_url, is_license);

		if (!sbom_doc)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!sbomtool_spdx2_structure_creation_info(&pkg_client, sbom_doc, creation_time, agent_name, agent_url, is_tool))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		int eflag = pkgconf_pkg_traverse(&pkg_client, &world, sbomtool_spdx2_package_add_package,  sbom_doc, 2000, 0);

		if (eflag != PKGCONF_PKG_ERRF_OK)
		{
			ret = EXIT_FAILURE;
			goto out;
		}
	}
	else if (sbom_format == SBOMTOOL_FORMAT_SPDX3)
	{
		spdx_document.creation_info_id = creation_id;
		spdx_document.timestamp = creation_time;
		spdx_document.agent_name = agent_name;

		if (is_license)
			spdx_document.data_license = sbom_license;

		sbom_doc = sbomtool_spdx3_structure_new(&pkg_client, &spdx_document, is_tool);

		if (!sbom_doc)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		spdx_document.relationships = pkgconfcli_serialize_array_new();

		if (!spdx_document.relationships)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		spdx_document.licenses = pkgconfcli_serialize_array_new();

		if (!spdx_document.licenses)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		spdx_document.packages = pkgconfcli_serialize_array_new();

		if (!spdx_document.packages)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		spdx_document.software_sbom = pkgconfcli_serialize_array_new();

		if (!spdx_document.software_sbom)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		spdx_document.maintainers = pkgconfcli_serialize_array_new();

		if (!spdx_document.maintainers)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		int eflag = pkgconf_pkg_traverse(&pkg_client, &world, sbomtool_spdx3_software_add_package,  &spdx_document, 2000, 0);

		if (eflag != PKGCONF_PKG_ERRF_OK)
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!pkgconfcli_serialize_array_append_move(spdx_document.maintainers, spdx_document.graph))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!pkgconfcli_serialize_array_append_move(spdx_document.licenses, spdx_document.graph))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!pkgconfcli_serialize_array_append_move(spdx_document.software_sbom, spdx_document.graph))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!pkgconfcli_serialize_array_append_move(spdx_document.packages, spdx_document.graph))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!pkgconfcli_serialize_array_append_move(spdx_document.relationships, spdx_document.graph))
		{
			ret = EXIT_FAILURE;
			goto out;
		}

		if (!pkgconfcli_serialize_array_add_take(spdx_document.graph, spdx_document.sbom_document))
		{
			ret = EXIT_FAILURE;
			goto out;
		}
	}

	pkgconf_buffer_t buffer = PKGCONF_BUFFER_INITIALIZER;
	bool bool_ret = false;
	bool_ret = pkgconfcli_serialize_value_to_buf(&buffer, sbom_doc, 0);

	if (bool_ret)
	{
		bool_ret = pkgconf_output_file_fmt(sbom_out, "%s\n", pkgconf_buffer_str(&buffer));
		if (!bool_ret)
			pkgconf_error(&pkg_client, "%s: Could not output to file: %s", app_name, strerror(errno));
	}
	else
		pkgconf_error(&pkg_client, "%s: Could not serialize SPDX document", app_name);

	pkgconf_buffer_finalize(&buffer);

	ret = EXIT_SUCCESS;

out:
	pkgconfcli_serialize_value_free(sbom_doc);
	free(spdx_document.relationships);
	free(spdx_document.licenses);
	free(spdx_document.software_sbom);
	free(spdx_document.packages);
	free(spdx_document.maintainers);

	pkgconf_solution_free(&pkg_client, &world);
	pkgconf_queue_free(&pkgq);
	pkgconf_cross_personality_deinit(personality);
	pkgconf_client_deinit(&pkg_client);

	return ret;
}
