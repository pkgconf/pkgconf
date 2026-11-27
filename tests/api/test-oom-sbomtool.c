/*
 * test-oom-sbomtool.c
 * Allocation-failure (OOM) tests for spdxtool, using the oom.h injection
 * harness.  For each target, a failure is injected at every successive
 * allocation; the target must report the error gracefully (NULL) and, under
 * ASAN, leak nothing on the error path.
 *
 * SPDX-License-Identifier: pkgconf
 *
 * Copyright (c) 2026 pkgconf authors (see AUTHORS).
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
#include "oom.h"
#include "serialize.h"
#include "cyclonedx/structure.h"
#include "cyclonedx/component.h"
#include "cyclonedx/dependencies.h"
#include "spdx3/structure.h"
#include "spdx3/software.h"
#include "spdx2/structure.h"
#include "spdx2/packages.h"
#include "spdx2/relationships.h"
#include "util.h"

static pkgconf_client_t *g_client;

static void
oom_setup(void)
{
	g_client = test_client_new();
	// Mirror cli/spdxtool/main.c: the constructors read these globals
	sbomtool_util_set_uri_root(g_client, "https://example.com/space name");
	sbomtool_util_set_uri_separator_colon(g_client, false);
	sbomtool_util_set_uri_separator_dash(g_client, false);
	sbomtool_util_set_sbom_version(g_client, "1.7");
	sbomtool_util_set_sbom_license(g_client, "CC0-1.0");
}

static void
create_pkg(pkgconf_pkg_t *pkg, pkgconf_node_t *node)
{
	memset(pkg, 0x00, sizeof(pkgconf_pkg_t));

	pkg->refcount = 1;
	pkg->id = "test";
	pkg->filename = "filename";
	pkg->realname = "just test";
	pkg->version = "1.0.0";
	pkg->description = "test package";
	pkg->url = "https://github.com/pkgconf/pkgconf";
	pkg->maintainer = "Me, Myself and I";
	pkg->source = "https://github.com/pkgconf/pkgconf";

	pkgconf_license_insert(g_client, &pkg->license, PKGCONF_LICENSE_EXPRESSION, "BSD-2-Clause");
	pkgconf_node_insert(node, "Copyright", &pkg->copyright);
}

/*
 * ==============================================
 * util / url
 * ==============================================
 */

static void
test_oom_util_id_string(void)
{
	char *id_str = NULL;
	OOM_TEST_PTR(id_str, sbomtool_util_get_sbom_id_string(g_client, "test", "test1"), free(id_str));
}

static void
test_oom_util_id_int(void)
{
	char *id_str = NULL;
	OOM_TEST_PTR(id_str, sbomtool_util_get_sbom_id_int(g_client, "test"), free(id_str));
}

// Test that num uri's also get escaped
static void
test_oom_util_escape_copyright_lines(void)
{
	pkgconf_list_t copyright_lines = PKGCONF_LIST_INITIALIZER;
	pkgconf_buffer_t buf = PKGCONF_BUFFER_INITIALIZER;
	char *copyright_id = NULL;

	TEST_ASSERT_NULL(sbomtool_util_escape_copyright_lines(NULL));
	TEST_ASSERT_NULL(sbomtool_util_escape_copyright_lines(&copyright_lines));

	pkgconf_bytecode_eval_str_to_buf(g_client, NULL, "1st copyright", NULL, &buf);
	pkgconf_bufferset_extend(&copyright_lines, &buf);
	pkgconf_buffer_finalize(&buf);

	memset(&buf, 0x00, sizeof(pkgconf_buffer_t));
	pkgconf_bytecode_eval_str_to_buf(g_client, NULL, "2nd copyright", NULL, &buf);
	pkgconf_bufferset_extend(&copyright_lines, &buf);
	pkgconf_buffer_finalize(&buf);

	OOM_TEST_PTR(copyright_id, sbomtool_util_escape_copyright_lines(&copyright_lines), free(copyright_id));

	pkgconf_bufferset_free(&copyright_lines);
}

/*
 * =========================
 * Check structure functions
 * =========================
 */
static void
test_oom_cyclonedx_structure_new(void)
{
	pkgconfcli_serialize_value_t *s;
	OOM_TEST_PTR(s, sbomtool_cyclonedx_structure_new(g_client, 1), pkgconfcli_serialize_value_free(s));
}

static void
test_oom_cyclonedx_structure_add_metadata(void)
{
	pkgconfcli_serialize_value_t *sbom_doc = sbomtool_cyclonedx_structure_new(g_client, 1);
	OOM_TEST_BOOL(sbomtool_cyclonedx_structure_add_metadata(g_client, sbom_doc, NULL, "test_agent_name", "https://example.com", true));
	pkgconfcli_serialize_value_free(sbom_doc);
}

static void
test_oom_cyclonedx_structure_add_license(void)
{
	pkgconfcli_serialize_value_t *sbom_doc = sbomtool_cyclonedx_structure_new(g_client, 1);

	OOM_TEST_BOOL(sbomtool_cyclonedx_structure_add_license(g_client, sbom_doc));
	pkgconfcli_serialize_value_free(sbom_doc);
}

static void
test_oom_spdx3_structure_new(void)
{
	pkgconfcli_serialize_value_t *s;
	sbomtool_spdx3_document_t spdx_document;

	memset(&spdx_document, 0x00, sizeof(sbomtool_spdx3_document_t));
	spdx_document.creation_info_id = "123";
	spdx_document.timestamp = "test";
	spdx_document.agent_name = "Agent name";

	OOM_TEST_PTR(s, sbomtool_spdx3_structure_new(g_client, &spdx_document, true), pkgconfcli_serialize_value_free(s));
}

static void
test_oom_spdx2_structure_new(void)
{
	pkgconfcli_serialize_value_t *s;

	OOM_TEST_PTR(s, sbomtool_spdx2_structure_new(g_client, "https://example.com", true), pkgconfcli_serialize_value_free(s));
}

static void
test_oom_spdx2_creation_info(void)
{
	pkgconfcli_serialize_value_t *s;

	s = sbomtool_spdx2_structure_new(g_client, "https://example.com", true);

	OOM_TEST_BOOL(sbomtool_spdx2_structure_creation_info(g_client, s, "test", "test agent", "https://example.com", true));

	pkgconfcli_serialize_value_free(s);
}

/*
 * ===================================
 * Check CycloneDX component functions
 * ===================================
 */
static void
test_oom_cyclonedx_component_new(void)
{
	pkgconfcli_serialize_value_t *s;
	OOM_TEST_PTR(s, sbomtool_cyclonedx_component_new(g_client, CYCLONEX_COMPONENT_APPLICATION, "test", "1.0.0", true), pkgconfcli_serialize_value_free(s));
}

static void
test_oom_cyclonedx_license(void)
{
	pkgconfcli_serialize_array_t *test_a = pkgconfcli_serialize_array_new();

	OOM_TEST_BOOL(sbomtool_cyclonedx_component_add_license(g_client, test_a, "BSD-2-Clause"));

	pkgconfcli_serialize_array_free(test_a);
}

static void
test_oom_cyclonedx_author(void)
{
	pkgconfcli_serialize_array_t *test_a = pkgconfcli_serialize_array_new();

	OOM_TEST_BOOL(sbomtool_cyclonedx_component_add_author(g_client, test_a, "test", "test@test.com", "+123123123"));

	pkgconfcli_serialize_array_free(test_a);
}

/*
 * ===================================
 * Check SPDX 2 package functions
 * ===================================
 */
static void
test_oom_spdx2_package_new(void)
{
	pkgconfcli_serialize_value_t *s;
	OOM_TEST_PTR(s, sbomtool_spdx2_package_new(g_client, "test", "1.2.3"), pkgconfcli_serialize_value_free(s));
}

static void
test_oom_spdx2_relationship_new(void)
{
	pkgconfcli_serialize_value_t *s;
	OOM_TEST_PTR(s, sbomtool_spdx2_relationship_new(g_client, "from", "to", "TEST_DEP"), pkgconfcli_serialize_value_free(s));
}

/*
 * ===============================
 * Check SPDX 3 software functions
 * ===============================
 */

static void
test_oom_spdx3_software_sbom(void)
{
	pkgconfcli_serialize_value_t *s;
	sbomtool_spdx3_document_t spdx_document;

	memset(&spdx_document, 0x00, sizeof(sbomtool_spdx3_document_t));
	spdx_document.creation_info_id = "123";
	spdx_document.timestamp = "test";
	spdx_document.agent_name = "Agent name";

	pkgconfcli_serialize_value_t *sbom_doc = sbomtool_spdx3_structure_new(g_client, &spdx_document, true);

	OOM_TEST_PTR(s, sbomtool_spdx3_software_sbom(g_client, &spdx_document, "test"), pkgconfcli_serialize_value_free(s));

	pkgconfcli_serialize_value_free(sbom_doc);
}

static void
test_oom_spdx3_software_package(void)
{
	pkgconfcli_serialize_value_t *s;
	sbomtool_spdx3_document_t spdx_document;
	pkgconfcli_serialize_value_t *sbom_obj = NULL;
	pkgconf_node_t node;
	pkgconf_pkg_t pkg;

	create_pkg(&pkg, &node);

	memset(&spdx_document, 0x00, sizeof(sbomtool_spdx3_document_t));
	spdx_document.creation_info_id = "123";
	spdx_document.timestamp = "test";
	spdx_document.agent_name = "Agent name";

	pkgconfcli_serialize_value_t *sbom_doc = sbomtool_spdx3_structure_new(g_client, &spdx_document, true);
	sbom_obj = sbomtool_spdx3_software_sbom(g_client, &spdx_document, "test");

	OOM_TEST_PTR(s, sbomtool_spdx3_software_package(g_client, &spdx_document, &pkg, sbom_obj), pkgconfcli_serialize_value_free(s));

	pkgconf_license_free(&pkg.license);
	pkgconfcli_serialize_value_free(sbom_obj);
	pkgconfcli_serialize_value_free(sbom_doc);
}

/*
 * ======================================
 * Check CycloneDX dependencies functions
 * ======================================
 */
static void
test_oom_cyclonedx_dependencies(void)
{
	pkgconfcli_serialize_value_t *s;
	pkgconfcli_serialize_array_t *test_a = pkgconfcli_serialize_array_new();

	OOM_TEST_PTR(s, sbomtool_cyclonedx_dependencies_new(g_client, "test", test_a), pkgconfcli_serialize_value_free(s));

	pkgconfcli_serialize_array_free(test_a);
}


int
main(int argc, const char **argv)
{
	(void) argc;
	const char *basename = pkgconf_path_find_basename(argv[0]);

	oom_setup();

	TEST_RUN(basename, test_oom_util_id_string);
	TEST_RUN(basename, test_oom_util_id_int);
	TEST_RUN(basename, test_oom_util_escape_copyright_lines);
	TEST_RUN(basename, test_oom_cyclonedx_structure_new);
	TEST_RUN(basename, test_oom_cyclonedx_structure_add_metadata);
	TEST_RUN(basename, test_oom_cyclonedx_structure_add_license);
	TEST_RUN(basename, test_oom_cyclonedx_component_new);
	TEST_RUN(basename, test_oom_cyclonedx_license);
	TEST_RUN(basename, test_oom_cyclonedx_author);
	TEST_RUN(basename, test_oom_cyclonedx_dependencies);
	TEST_RUN(basename, test_oom_spdx3_structure_new);
	TEST_RUN(basename, test_oom_spdx3_software_sbom);
	TEST_RUN(basename, test_oom_spdx3_software_package);
	TEST_RUN(basename, test_oom_spdx2_structure_new);
	TEST_RUN(basename, test_oom_spdx2_creation_info);
	TEST_RUN(basename, test_oom_spdx2_package_new);
	TEST_RUN(basename, test_oom_spdx2_relationship_new);

	pkgconf_client_free(g_client);
	return EXIT_SUCCESS;
}
