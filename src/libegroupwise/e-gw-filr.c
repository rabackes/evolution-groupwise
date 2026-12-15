/*
 * e-gw-filr.c: files in OpenText Filr, for attachments sent as links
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

#include <string.h>

#include <glib/gi18n-lib.h>
#include <json-glib/json-glib.h>
#include <libsoup/soup.h>

#include "e-gw-connection.h"
#include "e-gw-filr.h"

#define TIMEOUT_SECONDS 120
#define DEFAULT_DAYS_TO_EXPIRE 30
#define MAX_NAME_ATTEMPTS 20

struct _EGwFilr {
	SoupSession *soup;
	gchar *base;		/* https://host[:port] */
	gchar *host;
	gchar *authorization;
	gchar *trusted;		/* SHA-256 of a certificate the user accepted */

	GMutex lock;		/* of the refused certificate */
	gchar *refused_pem;
	GTlsCertificateFlags refused_errors;
};

typedef struct {
	EGwFilrProgressFunc func;
	gpointer user_data;
	guint64 sent, total;
	GCancellable *cancellable;	/* of the request */
	gint complete;			/* atomic: the server has all of it */
} Progress;

static gboolean
host_is_local (const gchar *host)
{
	return g_strcmp0 (host, "localhost") == 0 || g_strcmp0 (host, "127.0.0.1") == 0 || g_strcmp0 (host, "::1") == 0;
}

gchar *
e_gw_filr_normalize_url (const gchar *url,
			 GError **error)
{
	gchar *text, *with_scheme, *base = NULL;
	GUri *uri;

	g_return_val_if_fail (url != NULL, NULL);

	text = g_strstrip (g_strdup (url));
	with_scheme = strstr (text, "://") ? g_strdup (text) : g_strconcat ("https://", text, NULL);
	uri = *text ? g_uri_parse (with_scheme, G_URI_FLAGS_PARSE_RELAXED, NULL) : NULL;

	if (!uri || !g_uri_get_host (uri) || !*g_uri_get_host (uri) || g_uri_get_userinfo (uri)) {
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, _("“%s” is not the address of a Filr server"), text);
	} else if (g_strcmp0 (g_uri_get_scheme (uri), "https") != 0 &&
		   !(g_strcmp0 (g_uri_get_scheme (uri), "http") == 0 && host_is_local (g_uri_get_host (uri)))) {
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
			_("The address of the Filr server must begin with https://, otherwise the password would travel unencrypted"));
	} else {
		base = g_uri_join (G_URI_FLAGS_NONE, g_uri_get_scheme (uri), NULL, g_uri_get_host (uri),
			g_uri_get_port (uri), "", NULL, NULL);
	}

	g_clear_pointer (&uri, g_uri_unref);
	g_free (with_scheme);
	g_free (text);

	return base;
}

EGwFilr *
e_gw_filr_new (const gchar *url,
	       const gchar *user,
	       const gchar *password,
	       GError **error)
{
	EGwFilr *filr;
	GUri *uri;
	gchar *base, *plain, *encoded;

	g_return_val_if_fail (url != NULL, NULL);
	g_return_val_if_fail (user != NULL, NULL);
	g_return_val_if_fail (password != NULL, NULL);

	base = e_gw_filr_normalize_url (url, error);
	if (!base)
		return NULL;

	filr = g_new0 (EGwFilr, 1);
	g_mutex_init (&filr->lock);
	filr->base = base;
	uri = g_uri_parse (base, G_URI_FLAGS_NONE, NULL);
	filr->host = g_strdup (g_uri_get_host (uri));
	g_uri_unref (uri);

	plain = g_strconcat (user, ":", password, NULL);
	encoded = g_base64_encode ((const guchar *) plain, strlen (plain));
	filr->authorization = g_strconcat ("Basic ", encoded, NULL);
	memset (plain, 0, strlen (plain));
	memset (encoded, 0, strlen (encoded));
	g_free (plain);
	g_free (encoded);

	filr->soup = soup_session_new_with_options (
		"timeout", TIMEOUT_SECONDS,
		"user-agent", "evolution-groupwise/" PACKAGE_VERSION,
		NULL);

	return filr;
}

void
e_gw_filr_free (EGwFilr *filr)
{
	if (!filr)
		return;

	memset (filr->authorization, 0, strlen (filr->authorization));
	g_free (filr->authorization);
	g_free (filr->base);
	g_free (filr->host);
	g_free (filr->trusted);
	g_free (filr->refused_pem);
	g_mutex_clear (&filr->lock);
	g_object_unref (filr->soup);
	g_free (filr);
}

/* Only called for certificates GIO does not trust */
static gboolean
accept_certificate_cb (SoupMessage *message,
		       GTlsCertificate *certificate,
		       GTlsCertificateFlags errors,
		       EGwFilr *filr)
{
	gchar *fingerprint;
	gboolean trusted;

	if (e_gw_certificate_signed_by_user_ca (certificate, filr->host) ||
	    e_gw_certificate_trusted_with_issuers (certificate, errors, filr->host, NULL))
		return TRUE;

	fingerprint = e_gw_certificate_fingerprint (certificate);
	trusted = filr->trusted && g_ascii_strcasecmp (filr->trusted, fingerprint) == 0;
	g_free (fingerprint);
	if (trusted)
		return TRUE;

	/* For the question to the user */
	g_mutex_lock (&filr->lock);
	g_clear_pointer (&filr->refused_pem, g_free);
	g_object_get (certificate, "certificate-pem", &filr->refused_pem, NULL);
	filr->refused_errors = errors;
	g_mutex_unlock (&filr->lock);

	return FALSE;
}

void
e_gw_filr_set_trusted_certificate (EGwFilr *filr,
				   const gchar *fingerprint)
{
	g_free (filr->trusted);
	filr->trusted = g_strdup (fingerprint);
}

gchar *
e_gw_filr_dup_refused_certificate (EGwFilr *filr,
				   GTlsCertificateFlags *out_errors)
{
	gchar *pem;

	g_mutex_lock (&filr->lock);
	pem = g_strdup (filr->refused_pem);
	if (out_errors)
		*out_errors = filr->refused_errors;
	g_mutex_unlock (&filr->lock);

	return pem;
}

static void
wrote_body_data_cb (SoupMessage *message,
		    guint chunk_size,
		    Progress *progress)
{
	progress->sent += chunk_size;
	if (progress->sent >= progress->total)
		g_atomic_int_set (&progress->complete, TRUE);
	if (progress->func)
		progress->func (MIN (progress->sent, progress->total), progress->total, progress->user_data);
}

/* IDs are numbers or strings, depending on the kind of the object */
static gchar *
dup_member (JsonObject *object,
	    const gchar *name)
{
	JsonNode *node = object ? json_object_get_member (object, name) : NULL;
	GType type;

	if (!node || !JSON_NODE_HOLDS_VALUE (node))
		return NULL;

	type = json_node_get_value_type (node);
	if (type == G_TYPE_STRING)
		return json_node_dup_string (node);
	if (type == G_TYPE_INT64)
		return g_strdup_printf ("%" G_GINT64_FORMAT, json_node_get_int (node));

	return NULL;
}

static JsonObject *
get_object (JsonObject *object,
	    const gchar *name)
{
	JsonNode *node = object ? json_object_get_member (object, name) : NULL;

	return node && JSON_NODE_HOLDS_OBJECT (node) ? json_node_get_object (node) : NULL;
}

static gint64
get_int (JsonObject *object,
	 const gchar *name)
{
	JsonNode *node = object ? json_object_get_member (object, name) : NULL;

	return node && JSON_NODE_HOLDS_VALUE (node) && json_node_get_value_type (node) == G_TYPE_INT64 ?
		json_node_get_int (node) : 0;
}

static gboolean
get_boolean (JsonObject *object,
	     const gchar *name,
	     gboolean fallback)
{
	JsonNode *node = object ? json_object_get_member (object, name) : NULL;

	return node && JSON_NODE_HOLDS_VALUE (node) && json_node_get_value_type (node) == G_TYPE_BOOLEAN ?
		json_node_get_boolean (node) : fallback;
}

/* The documentation has times as milliseconds, the server sends ISO 8601 */
static gint64
get_time (JsonObject *object,
	  const gchar *name)
{
	gchar *text = dup_member (object, name);
	gint64 result = get_int (object, name) / 1000;

	if (!result && text) {
		GDateTime *time = g_date_time_new_from_iso8601 (text, NULL);

		if (time) {
			result = g_date_time_to_unix (time);
			g_date_time_unref (time);
		}
	}
	g_free (text);

	return result;
}

static void
set_http_error (GError **error,
		EGwFilr *filr,
		guint status,
		JsonObject *object)
{
	gchar *code = dup_member (object, "code");
	gchar *text = dup_member (object, "message");

	if (status == SOUP_STATUS_UNAUTHORIZED) {
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
			_("Filr does not accept the user name or the password"));
	} else if (status >= 300 && status < 400) {
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
			_("%s leads to another page instead of answering; its login (single sign-on?) is not supported"), filr->host);
	} else if (g_strcmp0 (code, "FILE_EXISTS") == 0) {
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_EXISTS, _("The file already exists in Filr"));
	} else if (text && *text) {
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, _("Filr reports: %s"), text);
	} else {
		g_set_error (error, G_IO_ERROR, status == SOUP_STATUS_NOT_FOUND ? G_IO_ERROR_NOT_FOUND : G_IO_ERROR_FAILED,
			_("Filr answers with HTTP %u %s"), status, code ? code : soup_status_get_phrase (status));
	}

	g_free (code);
	g_free (text);
}

/* Sends a request. The answer comes in @out_parser if it is wanted: a JSON
 * object then, anything else is an error. */
static gboolean
request_sync (EGwFilr *filr,
	      const gchar *method,
	      const gchar *path,
	      const gchar *content_type,
	      GInputStream *body,
	      gint64 body_size,
	      Progress *progress,
	      JsonParser **out_parser,
	      GCancellable *cancellable,
	      GError **error)
{
	SoupMessage *message;
	JsonParser *parser;
	JsonNode *root = NULL;
	GBytes *bytes;
	gchar *url;
	gboolean success = FALSE;
	GError *local_error = NULL;
	guint status;

	url = g_strconcat (filr->base, "/rest", path, NULL);
	message = soup_message_new (method, url);
	g_free (url);
	g_return_val_if_fail (message != NULL, FALSE);

	/* The password goes to this server only, and with the first request:
	 * an upload is not to be sent twice */
	soup_message_add_flags (message, SOUP_MESSAGE_NO_REDIRECT);
	soup_message_disable_feature (message, SOUP_TYPE_AUTH_MANAGER);
	soup_message_headers_replace (soup_message_get_request_headers (message), "Authorization", filr->authorization);
	soup_message_headers_replace (soup_message_get_request_headers (message), "Accept", "application/json");
	g_signal_connect (message, "accept-certificate", G_CALLBACK (accept_certificate_cb), filr);
	if (progress)
		g_signal_connect (message, "wrote-body-data", G_CALLBACK (wrote_body_data_cb), progress);
	if (body)
		soup_message_set_request_body (message, content_type, body, body_size);

	bytes = soup_session_send_and_read (filr->soup, message, cancellable, &local_error);
	status = soup_message_get_status (message);
	g_debug ("filr: %s %s: HTTP %u", method, path, status);
	if (!bytes) {
		gchar *refused = e_gw_filr_dup_refused_certificate (filr, NULL);

		/* One error the caller can ask the user about */
		if (refused && g_error_matches (local_error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE)) {
			g_clear_error (&local_error);
			g_set_error (&local_error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE,
				_("The certificate of %s is not trusted"), filr->host);
		}
		g_free (refused);
		g_propagate_error (error, local_error);
		g_object_unref (message);
		return FALSE;
	}

	parser = json_parser_new ();
	if (g_bytes_get_size (bytes) > 0 &&
	    json_parser_load_from_data (parser, g_bytes_get_data (bytes, NULL), g_bytes_get_size (bytes), NULL))
		root = json_parser_get_root (parser);
	if (root && !JSON_NODE_HOLDS_OBJECT (root))
		root = NULL;

	if (status < 200 || status >= 300)
		set_http_error (error, filr, status, root ? json_node_get_object (root) : NULL);
	else if (out_parser && !root)
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, _("%s does not answer like a Filr server"), filr->host);
	else
		success = TRUE;

	if (success && out_parser)
		*out_parser = g_steal_pointer (&parser);

	g_clear_object (&parser);
	g_bytes_unref (bytes);
	g_object_unref (message);

	return success;
}

static JsonObject *
parser_object (JsonParser *parser)
{
	return json_node_get_object (json_parser_get_root (parser));
}

EGwFilrInfo *
e_gw_filr_get_info_sync (EGwFilr *filr,
			 GCancellable *cancellable,
			 GError **error)
{
	EGwFilrInfo *info;
	JsonParser *parser = NULL;
	JsonObject *self, *config;
	gint64 value;

	g_return_val_if_fail (filr != NULL, NULL);

	if (!request_sync (filr, SOUP_METHOD_GET, "/self?from_mail_plugin=true", NULL, NULL, 0, NULL,
			   &parser, cancellable, error))
		return NULL;

	self = parser_object (parser);
	config = get_object (self, "email_plugin_config");

	info = g_new0 (EGwFilrInfo, 1);
	info->user_name = dup_member (self, "title");
	info->folder_id = dup_member (get_object (self, "hidden_mails_folder"), "id");
	info->enabled = get_boolean (config, "enabled", FALSE);
	info->anonymous = get_boolean (config, "anonymous", TRUE);
	value = get_int (config, "attachment_size");
	info->limit_mb = value > 0 && value <= G_MAXINT ? (guint) value : 0;
	value = get_int (config, "days_to_expire");
	info->days_to_expire = value > 0 && value <= 36500 ? (guint) value : DEFAULT_DAYS_TO_EXPIRE;
	g_object_unref (parser);

	/* Only to show it */
	parser = NULL;
	if (request_sync (filr, SOUP_METHOD_GET, "/release_info", NULL, NULL, 0, NULL, &parser, cancellable, NULL)) {
		info->version = dup_member (parser_object (parser), "product_version");
		g_object_unref (parser);
	}

	return info;
}

void
e_gw_filr_info_free (EGwFilrInfo *info)
{
	if (!info)
		return;

	g_free (info->version);
	g_free (info->user_name);
	g_free (info->folder_id);
	g_free (info);
}

static gchar *
md5_of_file (GFile *file,
	     guint64 *out_size,
	     GCancellable *cancellable,
	     GError **error)
{
	GFileInputStream *input = g_file_read (file, cancellable, error);
	GChecksum *checksum;
	guchar buffer[65536];
	gssize length;
	gchar *result = NULL;

	if (!input)
		return NULL;

	*out_size = 0;
	checksum = g_checksum_new (G_CHECKSUM_MD5);
	while ((length = g_input_stream_read (G_INPUT_STREAM (input), buffer, sizeof (buffer), cancellable, error)) > 0) {
		g_checksum_update (checksum, buffer, length);
		*out_size += length;
	}
	if (length == 0)
		result = g_strdup (g_checksum_get_string (checksum));
	g_checksum_free (checksum);
	g_object_unref (input);

	return result;
}

/* "report.pdf" -> "report (20261213-174205-2).pdf" */
static gchar *
other_name (const gchar *name,
	    guint attempt)
{
	const gchar *dot = strrchr (name, '.');
	GDateTime *now = g_date_time_new_now_local ();
	gchar *stamp = g_date_time_format (now, "%Y%m%d-%H%M%S");
	gsize stem = dot && dot != name ? (gsize) (dot - name) : strlen (name);
	gchar *result;

	result = g_strdup_printf ("%.*s (%s-%u)%s", (gint) stem, name, stamp, attempt, name + stem);
	g_free (stamp);
	g_date_time_unref (now);

	return result;
}

static void
upload_cancelled_cb (GCancellable *cancellable,
		     Progress *progress)
{
	if (!g_atomic_int_get (&progress->complete))
		g_cancellable_cancel (progress->cancellable);
}

EGwFilrFile *
e_gw_filr_upload_sync (EGwFilr *filr,
		       const gchar *folder_id,
		       const gchar *name,
		       GFile *file,
		       EGwFilrProgressFunc func,
		       gpointer user_data,
		       GCancellable *cancellable,
		       GError **error)
{
	EGwFilrFile *result = NULL;
	JsonParser *parser = NULL;
	guint64 size = 0;
	guint attempt;
	gchar *md5, *escaped_folder, *safe_name, *try_name;

	g_return_val_if_fail (filr != NULL, NULL);
	g_return_val_if_fail (folder_id != NULL, NULL);
	g_return_val_if_fail (name != NULL && *name, NULL);

	md5 = md5_of_file (file, &size, cancellable, error);
	if (!md5)
		return NULL;

	escaped_folder = g_uri_escape_string (folder_id, NULL, FALSE);
	safe_name = g_strdelimit (g_strdup (name), "/\\", '_');
	try_name = g_strdup (safe_name);

	for (attempt = 1; !parser; attempt++) {
		GFileInputStream *input = g_file_read (file, cancellable, error);
		GError *local_error = NULL;
		Progress progress = { func, user_data, 0, size, NULL, FALSE };
		gchar *escaped_name, *path;
		gulong cancel_id;

		if (!input)
			break;

		escaped_name = g_uri_escape_string (try_name, NULL, FALSE);
		path = g_strdup_printf ("/folders/%s/library_files?file_name=%s&md5=%s&from_mail_plugin=true",
			escaped_folder, escaped_name, md5);
		/* Once the server has everything it keeps the file: a cancel
		 * waits for the answer then, to know what to delete */
		progress.cancellable = g_cancellable_new ();
		cancel_id = cancellable ?
			g_cancellable_connect (cancellable, G_CALLBACK (upload_cancelled_cb), &progress, NULL) : 0;
		request_sync (filr, SOUP_METHOD_POST, path, "application/octet-stream", G_INPUT_STREAM (input), size,
			&progress, &parser, progress.cancellable, &local_error);
		g_cancellable_disconnect (cancellable, cancel_id);
		g_object_unref (progress.cancellable);
		g_free (path);
		g_free (escaped_name);
		g_object_unref (input);

		if (parser)
			break;
		if (!g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_EXISTS) || attempt >= MAX_NAME_ATTEMPTS) {
			g_propagate_error (error, local_error);
			break;
		}
		g_clear_error (&local_error);
		g_free (try_name);
		try_name = other_name (safe_name, attempt);
	}

	if (parser) {
		JsonObject *object = parser_object (parser);

		result = g_new0 (EGwFilrFile, 1);
		result->file_id = dup_member (object, "id");
		result->entry_id = dup_member (get_object (object, "owning_entity"), "id");
		result->name = g_steal_pointer (&try_name);
		g_object_unref (parser);

		if (!result->file_id || !result->entry_id) {
			g_set_error (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, _("%s does not answer like a Filr server"), filr->host);
			if (result->file_id)
				e_gw_filr_delete_sync (filr, result->file_id, NULL, NULL);
			g_clear_pointer (&result, e_gw_filr_file_free);
		} else if (g_cancellable_set_error_if_cancelled (cancellable, error)) {
			e_gw_filr_delete_sync (filr, result->file_id, NULL, NULL);
			g_clear_pointer (&result, e_gw_filr_file_free);
		}
	}

	g_free (try_name);
	g_free (safe_name);
	g_free (escaped_folder);
	g_free (md5);

	return result;
}

/* The link to the file itself. It goes into mails: web addresses only. */
static gchar *
dup_download_link (EGwFilr *filr,
		   JsonObject *share)
{
	JsonNode *node = json_object_get_member (share, "permalinks");
	JsonArray *links = node && JSON_NODE_HOLDS_ARRAY (node) ? json_node_get_array (node) : NULL;
	guint ii;

	for (ii = 0; links && ii < json_array_get_length (links); ii++) {
		JsonNode *element = json_array_get_element (links, ii);
		JsonObject *link = JSON_NODE_HOLDS_OBJECT (element) ? json_node_get_object (element) : NULL;
		gchar *rel = dup_member (link, "rel"), *href = NULL, *url = NULL;

		if (g_strcmp0 (rel, "download") == 0)
			href = dup_member (link, "href");
		if (href)
			url = g_uri_resolve_relative (filr->base, href, G_URI_FLAGS_PARSE_RELAXED | G_URI_FLAGS_ENCODED, NULL);
		g_free (href);
		g_free (rel);

		if (url && (g_str_has_prefix (url, "https://") || g_str_has_prefix (url, "http://")))
			return url;
		g_free (url);
	}

	return NULL;
}

gboolean
e_gw_filr_share_sync (EGwFilr *filr,
		      EGwFilrFile *file,
		      guint days_to_expire,
		      GCancellable *cancellable,
		      GError **error)
{
	GInputStream *body;
	JsonParser *parser = NULL;
	gchar *json, *escaped, *path;
	gboolean success;

	g_return_val_if_fail (filr != NULL, FALSE);
	g_return_val_if_fail (file != NULL && file->entry_id != NULL, FALSE);
	g_return_val_if_fail (days_to_expire > 0, FALSE);

	json = g_strdup_printf ("{\"recipient\":{\"type\":\"public_link\"},\"days_to_expire\":%u}", days_to_expire);
	escaped = g_uri_escape_string (file->entry_id, NULL, FALSE);
	path = g_strdup_printf ("/folder_entries/%s/shares", escaped);
	body = g_memory_input_stream_new_from_data (json, strlen (json), NULL);

	success = request_sync (filr, SOUP_METHOD_POST, path, "application/json", body, strlen (json), NULL,
		&parser, cancellable, error);
	if (success) {
		g_free (file->url);
		file->url = dup_download_link (filr, parser_object (parser));
		file->expires = get_time (parser_object (parser), "expiration");
		g_object_unref (parser);
		if (!file->url) {
			g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, _("Filr gives no link to the file"));
			success = FALSE;
		}
	}

	g_object_unref (body);
	g_free (path);
	g_free (escaped);
	g_free (json);

	return success;
}

gboolean
e_gw_filr_delete_sync (EGwFilr *filr,
		       const gchar *file_id,
		       GCancellable *cancellable,
		       GError **error)
{
	gchar *escaped, *path;
	gboolean success;

	g_return_val_if_fail (filr != NULL, FALSE);
	g_return_val_if_fail (file_id != NULL, FALSE);

	escaped = g_uri_escape_string (file_id, NULL, FALSE);
	path = g_strconcat ("/files/", escaped, NULL);
	success = request_sync (filr, SOUP_METHOD_DELETE, path, NULL, NULL, 0, NULL, NULL, cancellable, error);
	g_free (path);
	g_free (escaped);

	return success;
}

void
e_gw_filr_file_free (EGwFilrFile *file)
{
	if (!file)
		return;

	g_free (file->file_id);
	g_free (file->entry_id);
	g_free (file->name);
	g_free (file->url);
	g_free (file);
}

/* TRUE when the entry has links and all of them have expired at @now */
static gboolean
links_expired_sync (EGwFilr *filr,
		    const gchar *entry_id,
		    gint64 now,
		    GCancellable *cancellable,
		    GError **error)
{
	JsonParser *parser = NULL;
	JsonNode *node;
	JsonArray *shares;
	gchar *escaped, *path;
	gboolean expired = FALSE;
	guint ii;

	escaped = g_uri_escape_string (entry_id, NULL, FALSE);
	path = g_strdup_printf ("/folder_entries/%s/shares", escaped);
	g_free (escaped);
	if (!request_sync (filr, SOUP_METHOD_GET, path, NULL, NULL, 0, NULL, &parser, cancellable, error)) {
		g_free (path);
		return FALSE;
	}
	g_free (path);

	node = json_object_get_member (parser_object (parser), "items");
	shares = node && JSON_NODE_HOLDS_ARRAY (node) ? json_node_get_array (node) : NULL;
	for (ii = 0; shares && ii < json_array_get_length (shares); ii++) {
		JsonNode *element = json_array_get_element (shares, ii);
		gint64 expires = JSON_NODE_HOLDS_OBJECT (element) ?
			get_time (json_node_get_object (element), "expiration") : 0;

		/* one that does not expire, or not yet, keeps the file */
		expired = expires > 0 && expires <= now;
		if (!expired)
			break;
	}
	g_object_unref (parser);

	return expired;
}

#define LIST_PAGE 100

gboolean
e_gw_filr_remove_expired_sync (EGwFilr *filr,
			       const gchar *folder_id,
			       gint64 now,
			       guint *out_removed,
			       GCancellable *cancellable,
			       GError **error)
{
	GPtrArray *expired;
	gchar *escaped;
	gint64 first = 0, total = 0;
	gboolean success = TRUE;
	guint ii, removed = 0;

	g_return_val_if_fail (filr != NULL, FALSE);
	g_return_val_if_fail (folder_id != NULL, FALSE);

	/* What to delete is collected first: deleting while paging through
	 * the folder would move the pages */
	expired = g_ptr_array_new_with_free_func (g_free);
	escaped = g_uri_escape_string (folder_id, NULL, FALSE);
	do {
		JsonParser *parser = NULL;
		JsonNode *node;
		JsonArray *items;
		gchar *path;
		guint length;

		path = g_strdup_printf ("/folders/%s/library_children?first=%" G_GINT64_FORMAT "&count=%d",
			escaped, first, LIST_PAGE);
		success = request_sync (filr, SOUP_METHOD_GET, path, NULL, NULL, 0, NULL, &parser, cancellable, error);
		g_free (path);
		if (!success)
			break;

		total = get_int (parser_object (parser), "total");
		node = json_object_get_member (parser_object (parser), "items");
		items = node && JSON_NODE_HOLDS_ARRAY (node) ? json_node_get_array (node) : NULL;
		length = items ? json_array_get_length (items) : 0;
		for (ii = 0; ii < length && success; ii++) {
			JsonNode *element = json_array_get_element (items, ii);
			JsonObject *item = JSON_NODE_HOLDS_OBJECT (element) ? json_node_get_object (element) : NULL;
			gchar *type = dup_member (item, "doc_type");
			gchar *file_id = dup_member (item, "id");
			gchar *entry_id = dup_member (get_object (item, "owning_entity"), "id");
			GError *local_error = NULL;

			if (g_strcmp0 (type, "file") == 0 && file_id && entry_id) {
				if (links_expired_sync (filr, entry_id, now, cancellable, &local_error))
					g_ptr_array_add (expired, g_steal_pointer (&file_id));
				else if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
					success = FALSE;
				if (local_error)
					g_debug ("filr: links of entry %s: %s", entry_id, local_error->message);
			}
			if (!success)
				g_propagate_error (error, local_error);
			else
				g_clear_error (&local_error);
			g_free (entry_id);
			g_free (file_id);
			g_free (type);
		}
		g_object_unref (parser);
		first += length;
		if (!length)
			break;
	} while (success && first < total);
	g_free (escaped);

	for (ii = 0; success && ii < expired->len; ii++) {
		GError *local_error = NULL;

		if (e_gw_filr_delete_sync (filr, expired->pdata[ii], cancellable, &local_error)) {
			removed++;
		} else if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
			g_propagate_error (error, local_error);
			success = FALSE;
		} else {
			g_debug ("filr: expired file %s stays: %s", (const gchar *) expired->pdata[ii], local_error->message);
			g_clear_error (&local_error);
		}
	}
	g_ptr_array_unref (expired);

	if (out_removed)
		*out_removed = removed;

	return success;
}
