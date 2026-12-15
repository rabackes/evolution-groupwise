/*
 * test-filr.c: e-gw-filr.c against the mock Filr server (tests/mock/mock_filr.py)
 *
 * Copyright (C) 2026 bond Software Entwicklung GmbH
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 *
 * This library is free software: you can redistribute it and/or modify it
 * under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation; either version 2.1 of the License, or (at
 * your option) any later version.
 *
 * This library is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
 * or FITNESS FOR A PARTICULAR PURPOSE. See the GNU Lesser General Public
 * License for more details.
 */

#include <stdlib.h>
#include <string.h>

#include <glib/gstdio.h>
#include <libsoup/soup.h>

#include "e-gw-filr.h"

#define USER "täst"
#define PASSWORD "pässwort"

static gchar *base;

static GBytes *
get_url (const gchar *url)
{
	SoupSession *session = soup_session_new ();
	SoupMessage *message = soup_message_new (SOUP_METHOD_GET, url);
	GBytes *bytes = soup_session_send_and_read (session, message, NULL, NULL);

	g_assert_nonnull (bytes);
	g_assert_cmpuint (soup_message_get_status (message), ==, 200);
	g_object_unref (message);
	g_object_unref (session);

	return bytes;
}

static void
mock_set (const gchar *path)
{
	gchar *url = g_strconcat (base, "/_test/", path, NULL);

	g_bytes_unref (get_url (url));
	g_free (url);
}

static void
assert_mock (const gchar *path,
	     const gchar *expected)
{
	gchar *url = g_strconcat (base, "/_test/", path, NULL);
	GBytes *bytes = get_url (url);

	g_assert_cmpmem (g_bytes_get_data (bytes, NULL), g_bytes_get_size (bytes), expected, strlen (expected));
	g_bytes_unref (bytes);
	g_free (url);
}

static EGwFilr *
new_filr (void)
{
	GError *error = NULL;
	EGwFilr *filr;

	mock_set ("filr-reset");
	filr = e_gw_filr_new (base, USER, PASSWORD, &error);
	g_assert_no_error (error);

	return filr;
}

static GFile *
temp_file (gsize size)
{
	GFileIOStream *stream;
	GError *error = NULL;
	GFile *file = g_file_new_tmp ("test-filr-XXXXXX", &stream, &error);
	gchar *data = g_malloc (size + 1);

	g_assert_no_error (error);
	g_object_unref (stream);
	memset (data, 'x', size);
	g_file_replace_contents (file, data, size, NULL, FALSE, 0, NULL, NULL, &error);
	g_assert_no_error (error);
	g_free (data);

	return file;
}

static void
test_url (void)
{
	static const gchar *addresses[][2] = {
		{ "filr.example.com", "https://filr.example.com" },
		{ " filr.example.com ", "https://filr.example.com" },
		{ "https://filr.example.com/", "https://filr.example.com" },
		{ "https://filr.example.com:8443/rest/self?x=1#y", "https://filr.example.com:8443" },
		{ "filr.example.com:8443", "https://filr.example.com:8443" },
		{ "http://localhost:1234/", "http://localhost:1234" },
		{ "http://filr.example.com", NULL },
		{ "http://localhost.example.com", NULL },
		{ "ftp://filr.example.com", NULL },
		{ "https://user:secret@filr.example.com", NULL },
		{ "https://", NULL },
		{ "", NULL }
	};
	guint ii;

	for (ii = 0; ii < G_N_ELEMENTS (addresses); ii++) {
		GError *error = NULL;
		gchar *url = e_gw_filr_normalize_url (addresses[ii][0], &error);

		g_assert_cmpstr (url, ==, addresses[ii][1]);
		if (addresses[ii][1])
			g_assert_no_error (error);
		else
			g_assert_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT);
		g_clear_error (&error);
		g_free (url);
	}
}

static void
test_info (void)
{
	EGwFilr *filr = new_filr ();
	GError *error = NULL;
	EGwFilrInfo *info = e_gw_filr_get_info_sync (filr, NULL, &error);

	g_assert_no_error (error);
	g_assert_cmpstr (info->version, ==, "26.2");
	g_assert_cmpstr (info->user_name, ==, "Täst User");
	g_assert_cmpstr (info->folder_id, ==, "50");
	g_assert_true (info->enabled);
	g_assert_true (info->anonymous);
	g_assert_cmpuint (info->limit_mb, ==, 10);
	g_assert_cmpuint (info->days_to_expire, ==, 30);
	e_gw_filr_info_free (info);
	e_gw_filr_free (filr);
}

static void
test_login (void)
{
	EGwFilr *filr;
	GError *error = NULL;

	mock_set ("filr-reset");
	filr = e_gw_filr_new (base, USER, "wrong", NULL);
	g_assert_null (e_gw_filr_get_info_sync (filr, NULL, &error));
	g_assert_error (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED);
	g_clear_error (&error);
	e_gw_filr_free (filr);

	/* A login page elsewhere: the password must not go there */
	filr = new_filr ();
	mock_set ("filr?redirect=1");
	g_assert_null (e_gw_filr_get_info_sync (filr, NULL, &error));
	g_assert_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED);
	g_clear_error (&error);
	assert_mock ("filr-evil", "0");
	e_gw_filr_free (filr);
}

static void
progress_cb (guint64 sent,
	     guint64 total,
	     gpointer user_data)
{
	guint64 *last = user_data;

	g_assert_cmpuint (total, ==, 300000);
	g_assert_cmpuint (sent, >=, *last);
	*last = sent;
}

static void
test_upload (void)
{
	EGwFilr *filr = new_filr ();
	GFile *file = temp_file (300000);
	GError *error = NULL;
	EGwFilrFile *first, *second;
	guint64 last = 0;
	gint64 in_days;
	GBytes *bytes;

	first = e_gw_filr_upload_sync (filr, "50", "Übersicht & Plan/1.pdf", file, progress_cb, &last, NULL, &error);
	g_assert_no_error (error);
	g_assert_cmpuint (last, ==, 300000);
	g_assert_cmpstr (first->name, ==, "Übersicht & Plan_1.pdf");

	g_assert_true (e_gw_filr_share_sync (filr, first, 5, NULL, &error));
	g_assert_no_error (error);
	in_days = first->expires - g_get_real_time () / G_USEC_PER_SEC;
	g_assert_cmpint (in_days, >, 5 * 86400 - 60);
	g_assert_cmpint (in_days, <=, 5 * 86400);
	/* For mails: plain ASCII, the query as the server gave it */
	g_assert_true (g_str_is_ascii (first->url));
	g_assert_true (g_str_has_suffix (first->url, "/%C3%9Cbersicht%20%26%20Plan_1.pdf?a=1&b=2"));
	bytes = get_url (first->url);
	g_assert_cmpuint (g_bytes_get_size (bytes), ==, 300000);
	g_bytes_unref (bytes);

	/* The name is taken: another one */
	second = e_gw_filr_upload_sync (filr, "50", "Übersicht & Plan/1.pdf", file, NULL, NULL, NULL, &error);
	g_assert_no_error (error);
	g_assert_cmpstr (second->name, !=, first->name);
	g_assert_true (g_str_has_prefix (second->name, "Übersicht & Plan_1 ("));
	g_assert_true (g_str_has_suffix (second->name, ").pdf"));

	g_assert_true (e_gw_filr_delete_sync (filr, first->file_id, NULL, &error));
	g_assert_no_error (error);
	g_assert_true (e_gw_filr_delete_sync (filr, second->file_id, NULL, &error));
	g_assert_no_error (error);
	assert_mock ("filr-files", "");
	g_assert_false (e_gw_filr_delete_sync (filr, first->file_id, NULL, &error));
	g_assert_error (error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
	g_clear_error (&error);

	e_gw_filr_file_free (first);
	e_gw_filr_file_free (second);
	g_file_delete (file, NULL, NULL);
	g_object_unref (file);
	e_gw_filr_free (filr);
}

static void
test_remove_expired (void)
{
	EGwFilr *filr = new_filr ();
	GFile *file = temp_file (10);
	GError *error = NULL;
	const gchar *names[] = { "a.txt", "b.txt", "c.txt", "d.txt", "e.txt", "f.txt" };
	EGwFilrFile *shared = NULL;
	guint ii, removed = 99;

	for (ii = 0; ii < G_N_ELEMENTS (names); ii++) {
		EGwFilrFile *uploaded = e_gw_filr_upload_sync (filr, "50", names[ii], file, NULL, NULL, NULL, &error);

		g_assert_no_error (error);
		if (ii == 5)
			shared = uploaded;
		else
			e_gw_filr_file_free (uploaded);
	}
	/* a: expired; b: two expired; c: one expired, one not yet; d: no
	 * link; e: a link that does not expire; f: a new link */
	mock_set ("filr-expire?name=a.txt&days=-1");
	mock_set ("filr-expire?name=b.txt&days=-2");
	mock_set ("filr-expire?name=b.txt&days=-1");
	mock_set ("filr-expire?name=c.txt&days=-1");
	mock_set ("filr-expire?name=c.txt&days=3");
	mock_set ("filr-expire?name=e.txt");
	g_assert_true (e_gw_filr_share_sync (filr, shared, 30, NULL, &error));
	g_assert_no_error (error);
	/* the listing comes in pages */
	mock_set ("filr?page=2");

	g_assert_true (e_gw_filr_remove_expired_sync (filr, "50", g_get_real_time () / G_USEC_PER_SEC,
		&removed, NULL, &error));
	g_assert_no_error (error);
	g_assert_cmpuint (removed, ==, 2);
	assert_mock ("filr-files", "c.txt:10;d.txt:10;e.txt:10;f.txt:10");

	/* in 40 days the new link has expired, too */
	g_assert_true (e_gw_filr_remove_expired_sync (filr, "50", g_get_real_time () / G_USEC_PER_SEC + 40 * 86400,
		&removed, NULL, &error));
	g_assert_cmpuint (removed, ==, 2);
	assert_mock ("filr-files", "d.txt:10;e.txt:10");

	/* a folder that is not there */
	g_assert_false (e_gw_filr_remove_expired_sync (filr, "51", 0, &removed, NULL, &error));
	g_assert_nonnull (error);
	g_clear_error (&error);

	e_gw_filr_file_free (shared);
	g_file_delete (file, NULL, NULL);
	g_object_unref (file);
	e_gw_filr_free (filr);
}

static void
test_upload_empty (void)
{
	EGwFilr *filr = new_filr ();
	GFile *file = temp_file (0);
	GError *error = NULL;
	EGwFilrFile *uploaded = e_gw_filr_upload_sync (filr, "50", "empty", file, NULL, NULL, NULL, &error);

	g_assert_no_error (error);
	assert_mock ("filr-files", "empty:0");
	e_gw_filr_file_free (uploaded);
	g_file_delete (file, NULL, NULL);
	g_object_unref (file);
	e_gw_filr_free (filr);
}

static void
test_share_refused (void)
{
	EGwFilr *filr = new_filr ();
	GFile *file = temp_file (10);
	GError *error = NULL;
	EGwFilrFile *uploaded;

	mock_set ("filr?share=0");
	uploaded = e_gw_filr_upload_sync (filr, "50", "a.txt", file, NULL, NULL, NULL, &error);
	g_assert_no_error (error);
	g_assert_false (e_gw_filr_share_sync (filr, uploaded, 5, NULL, &error));
	g_assert_error (error, G_IO_ERROR, G_IO_ERROR_FAILED);
	g_assert_nonnull (strstr (error->message, "You may not share this file"));
	g_assert_null (uploaded->url);
	g_clear_error (&error);
	e_gw_filr_file_free (uploaded);

	g_assert_null (e_gw_filr_upload_sync (filr, "51", "a.txt", file, NULL, NULL, NULL, &error));
	g_assert_nonnull (error);
	g_clear_error (&error);
	g_file_delete (file, NULL, NULL);
	g_object_unref (file);
	e_gw_filr_free (filr);
}

static gpointer
cancel_thread (gpointer cancellable)
{
	g_usleep (300000);
	g_cancellable_cancel (cancellable);

	return NULL;
}

static void
test_cancel (void)
{
	EGwFilr *filr = new_filr ();
	GCancellable *cancellable = g_cancellable_new ();
	GFile *file = temp_file (10);
	GError *error = NULL;
	GThread *thread;

	mock_set ("filr?delay=3");
	thread = g_thread_new ("cancel", cancel_thread, cancellable);
	g_assert_null (e_gw_filr_upload_sync (filr, "50", "a.txt", file, NULL, NULL, cancellable, &error));
	g_assert_error (error, G_IO_ERROR, G_IO_ERROR_CANCELLED);
	g_clear_error (&error);
	g_thread_join (thread);
	/* The server had it already */
	assert_mock ("filr-files", "");
	g_object_unref (cancellable);
	g_file_delete (file, NULL, NULL);
	g_object_unref (file);
	e_gw_filr_free (filr);
}

static void
test_tls (void)
{
	gchar *url = g_strconcat ("https://127.0.0.1:", g_getenv ("GW_MOCK_FILR_TLS_PORT"), NULL);
	gchar *directory = g_path_get_dirname (g_getenv ("GW_MOCK_CA"));
	EGwFilr *filr = e_gw_filr_new (url, USER, PASSWORD, NULL);
	EGwFilrInfo *info;
	GError *error = NULL;

	mock_set ("filr-reset");
	g_assert_null (e_gw_filr_get_info_sync (filr, NULL, &error));
	g_assert_error (error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE);
	g_clear_error (&error);

	/* A CA in the user's CA directory */
	g_setenv ("GROUPWISE_CA_DIR", directory, TRUE);
	info = e_gw_filr_get_info_sync (filr, NULL, &error);
	g_assert_no_error (error);
	g_setenv ("GROUPWISE_CA_DIR", "/nonexistent", TRUE);

	e_gw_filr_info_free (info);
	e_gw_filr_free (filr);
	g_free (directory);
	g_free (url);
}

int
main (int argc,
      char **argv)
{
	g_test_init (&argc, &argv, NULL);

	if (!g_getenv ("GW_MOCK_FILR_PORT")) {
		g_printerr ("GW_MOCK_FILR_PORT not set: run this test through tests/mock/run-with-mock.py\n");
		return 77;
	}
	base = g_strconcat ("http://127.0.0.1:", g_getenv ("GW_MOCK_FILR_PORT"), NULL);
	g_setenv ("GROUPWISE_CA_DIR", "/nonexistent", TRUE);

	g_test_add_func ("/filr/url", test_url);
	g_test_add_func ("/filr/info", test_info);
	g_test_add_func ("/filr/login", test_login);
	g_test_add_func ("/filr/upload", test_upload);
	g_test_add_func ("/filr/upload-empty", test_upload_empty);
	g_test_add_func ("/filr/remove-expired", test_remove_expired);
	g_test_add_func ("/filr/share-refused", test_share_refused);
	g_test_add_func ("/filr/cancel", test_cancel);
	g_test_add_func ("/filr/tls", test_tls);

	return g_test_run ();
}
