/*
 * e-gw-connection.c: a session with the SOAP interface of a GroupWise POA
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
 *
 * The requests mirror gwsoap.pas and gw_soap.py of the gwapi project:
 * envelope layout, login variants and element names.
 */

#include <string.h>

#include <glib/gi18n-lib.h>
#include <libsoup/soup.h>
#include <libxml/parser.h>

#include "e-gw-connection.h"
#include "e-gw-proxy.h"
#include "e-gw-xml.h"

#define ENVELOPE_START \
	"<?xml version=\"1.0\" encoding=\"UTF-8\"?>" \
	"<SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://schemas.xmlsoap.org/soap/envelope/\"" \
	" xmlns:SOAP-ENC=\"http://schemas.xmlsoap.org/soap/encoding/\"" \
	" xmlns:xsd=\"http://www.w3.org/1999/XMLSchema\"" \
	" xmlns:xsi=\"http://www.w3.org/1999/XMLSchema-instance\">" \
	"<SOAP-ENV:Header SOAP-ENV:encodingStyle=\"\">"
#define ENVELOPE_BODY \
	"</SOAP-ENV:Header>" \
	"<SOAP-ENV:Body xmlns:types=\"http://schemas.novell.com/2003/10/NCSP/types.xsd\"" \
	" SOAP-ENV:encodingStyle=\"\">"
#define ENVELOPE_END \
	"</SOAP-ENV:Body></SOAP-ENV:Envelope>"

#define DEFAULT_TIMEOUT 60
/* A post office that answers at all does so at once; without this, a
 * firewall that drops the packets keeps each login waiting for the whole
 * DEFAULT_TIMEOUT (unreachable on the road, without VPN) */
#define REACH_TIMEOUT 10
/* The application named in the login. A post office with Advanced
 * Authentication hands the second factor over to the client (OAuth2, the
 * identity provider's page with its chain chooser) only for the clients it
 * knows can do that, recognised by exactly this name: GroupWise Web's SOAP
 * client. For any other name it runs the user's default chain itself, e.g. a
 * smartphone push, and holds the login until the phone answers (tested on
 * GroupWise 26.2: neither a prefix nor a substring of it counts). Evolution
 * does the hand-over, so it has to name itself like that. Without Advanced
 * Authentication the name makes no difference. $GROUPWISE_SOAP_APPLICATION
 * sets another one, should a later post office decide differently. */
#define APPLICATION "gwsoap.js"

struct _EGwResponse {
	xmlDoc *doc;
	xmlNode *node;
};

struct _EGwConnection {
	GObject parent;

	/* Serializes requests: one POA session is one conversation */
	GRecMutex lock;
	SoupSession *soup;

	gchar *host;
	guint16 port;
	gboolean use_ssl;
	gboolean verify_ssl;

	EGwCertificateFunc certificate_func;
	gpointer certificate_data;
	GDestroyNotify certificate_destroy;

	EGwAaTokenFunc aa_token_func;		/* Advanced Authentication (MFA) token provider */
	gpointer aa_token_data;
	GDestroyNotify aa_token_destroy;
	GTlsCertificate *accepted_certificate;
	gchar *refused_pem;
	GTlsCertificateFlags refused_errors;

	gchar *session;
	gchar *login_user;
	gchar *login_password;
	gchar *proxy;		/* login as this user's proxy */
	EGwProxyRights proxy_rights;

	gchar *user_name;
	gchar *user_email;
	gchar *user_id;
	gchar *user_uuid;
	gchar *server_version;
};

G_DEFINE_QUARK (e-gw-error-quark, e_gw_error)

G_DEFINE_TYPE (EGwConnection, e_gw_connection, G_TYPE_OBJECT)

xmlNode *
e_gw_response_get_node (EGwResponse *response)
{
	g_return_val_if_fail (response != NULL, NULL);

	return response->node;
}

void
e_gw_response_free (EGwResponse *response)
{
	if (response) {
		xmlFreeDoc (response->doc);
		g_free (response);
	}
}

static void
clear_user_info (EGwConnection *cnc)
{
	g_clear_pointer (&cnc->session, g_free);
	g_clear_pointer (&cnc->user_name, g_free);
	g_clear_pointer (&cnc->user_email, g_free);
	g_clear_pointer (&cnc->user_id, g_free);
	g_clear_pointer (&cnc->user_uuid, g_free);
	g_clear_pointer (&cnc->server_version, g_free);
}

static void
clear_credentials (EGwConnection *cnc)
{
	if (cnc->login_password)
		memset (cnc->login_password, 0, strlen (cnc->login_password));
	g_clear_pointer (&cnc->login_password, g_free);
	g_clear_pointer (&cnc->login_user, g_free);
}

static gchar *
build_url (EGwConnection *cnc,
	   const gchar *path)
{
	return g_strdup_printf ("%s://%s:%u/%s", cnc->use_ssl ? "https" : "http", cnc->host, cnc->port, path);
}

/* The CA directory of the user: certificates of GroupWise agents signed by
 * a CA there count as trusted, without root rights and across renewals of
 * the agent certificates ($GROUPWISE_CA_DIR replaces the directory). */
static gchar *
user_ca_directory (void)
{
	const gchar *dir = g_getenv ("GROUPWISE_CA_DIR");

	return dir ? g_strdup (dir) : g_build_filename (g_get_user_config_dir (), "evolution-groupwise", "ca", NULL);
}

gboolean
e_gw_certificate_signed_by_user_ca (GTlsCertificate *certificate,
				    const gchar *host)
{
	gchar *path = user_ca_directory ();
	GDir *dir = g_dir_open (path, 0, NULL);
	GSocketConnectable *identity = g_network_address_new (host, 0);
	const gchar *name;
	gboolean trusted = FALSE;

	while (dir && !trusted && (name = g_dir_read_name (dir)) != NULL) {
		gchar *file = g_build_filename (path, name, NULL);
		GList *cas = g_tls_certificate_list_new_from_file (file, NULL), *link;

		for (link = cas; link && !trusted; link = g_list_next (link)) {
			if (g_tls_certificate_verify (certificate, identity, link->data) == 0) {
				g_debug ("certificate of %s signed by the CA in %s", host, file);
				trusted = TRUE;
			}
		}

		g_list_free_full (cas, g_object_unref);
		g_free (file);
	}

	if (dir)
		g_dir_close (dir);
	g_object_unref (identity);
	g_free (path);

	return trusted;
}

/* ------------------------------------------------------------------ */
/* Missing intermediate certificates
 *
 * Servers often send only their own certificate, without the intermediate
 * CA certificates. The certificate names where its issuer can be fetched
 * (Authority Information Access, caIssuers); Windows follows that, so the
 * GroupWise client accepts such servers. The same here: the issuers are
 * fetched (plain HTTP, at most a few steps) and the whole chain is then
 * checked against the CAs of the system, so a fetched certificate counts
 * only as part of a chain to a trusted root. */

#define AIA_MAX_STEPS 4
#define AIA_MAX_SIZE (64 * 1024)
#define AIA_TIMEOUT_SECONDS 15

G_LOCK_DEFINE_STATIC (aia_cache);
static GHashTable *aia_cache;	/* URL -> GBytes (DER) */

/* The caIssuers URL (http only) in the DER of a certificate; NULL: none.
 * The access description is the OID id-ad-caIssuers followed by the
 * location as a URI ([6] IA5String). */
static gchar *
aia_ca_issuers_url (const guint8 *der,
		    gsize len)
{
	static const guint8 oid[] = { 0x06, 0x08, 0x2b, 0x06, 0x01, 0x05, 0x05, 0x07, 0x30, 0x02 };
	gsize ii;

	for (ii = 0; ii + sizeof (oid) + 2 < len; ii++) {
		gsize pos = ii + sizeof (oid), url_len;

		if (memcmp (der + ii, oid, sizeof (oid)) != 0 || der[pos] != 0x86)
			continue;
		pos++;
		url_len = der[pos++];
		if (url_len == 0x81 && pos < len)
			url_len = der[pos++];
		else if (url_len > 0x7f)
			continue;
		if (pos + url_len > len || url_len < 8 || g_ascii_strncasecmp ((const gchar *) der + pos, "http://", 7) != 0)
			continue;

		return g_strndup ((const gchar *) der + pos, url_len);
	}

	return NULL;
}

/* Fetches @url (http://host[:port]/path) with a plain HTTP/1.0 request;
 * its own socket, so it works inside a TLS handshake of libsoup */
static GBytes *
aia_fetch (const gchar *url,
	   GCancellable *cancellable)
{
	GUri *uri = g_uri_parse (url, G_URI_FLAGS_NONE, NULL);
	GSocketClient *client;
	GSocketConnection *connection = NULL;
	GByteArray *answer = NULL;
	GBytes *body = NULL;
	gchar *request;
	const gchar *path;

	if (!uri || g_strcmp0 (g_uri_get_scheme (uri), "http") != 0 || !g_uri_get_host (uri)) {
		g_clear_pointer (&uri, g_uri_unref);
		return NULL;
	}

	client = g_socket_client_new ();
	g_socket_client_set_timeout (client, AIA_TIMEOUT_SECONDS);
	connection = g_socket_client_connect_to_host (client, g_uri_get_host (uri),
		g_uri_get_port (uri) > 0 ? g_uri_get_port (uri) : 80, cancellable, NULL);
	path = *g_uri_get_path (uri) ? g_uri_get_path (uri) : "/";
	request = g_strdup_printf ("GET %s%s%s HTTP/1.0\r\nHost: %s\r\nUser-Agent: evolution-groupwise/" PACKAGE_VERSION
		"\r\nConnection: close\r\n\r\n", path, g_uri_get_query (uri) ? "?" : "",
		g_uri_get_query (uri) ? g_uri_get_query (uri) : "", g_uri_get_host (uri));

	if (connection && g_output_stream_write_all (g_io_stream_get_output_stream (G_IO_STREAM (connection)),
						     request, strlen (request), NULL, cancellable, NULL)) {
		GInputStream *input = g_io_stream_get_input_stream (G_IO_STREAM (connection));
		guint8 buffer[4096];
		gssize got;

		answer = g_byte_array_new ();
		while ((got = g_input_stream_read (input, buffer, sizeof (buffer), cancellable, NULL)) > 0 &&
		       answer->len < AIA_MAX_SIZE)
			g_byte_array_append (answer, buffer, got);
		if (got != 0)
			g_clear_pointer (&answer, g_byte_array_unref);
	}

	/* "HTTP/1.x 200 ...", then the body after the empty line */
	if (answer && answer->len > 12 && memcmp (answer->data, "HTTP/1.", 7) == 0 && memcmp (answer->data + 8, " 200", 4) == 0) {
		guint ii;

		for (ii = 0; ii + 4 <= answer->len; ii++) {
			if (memcmp (answer->data + ii, "\r\n\r\n", 4) == 0) {
				body = g_bytes_new (answer->data + ii + 4, answer->len - ii - 4);
				break;
			}
		}
	}

	if (answer)
		g_byte_array_unref (answer);
	g_free (request);
	g_clear_object (&connection);
	g_object_unref (client);
	g_uri_unref (uri);

	return body;
}

/* The DER of a fetched certificate (DER as such, or PEM); NULL otherwise */
static GBytes *
aia_der (GBytes *data)
{
	gsize len;
	const gchar *text = g_bytes_get_data (data, &len);
	GTlsCertificate *pem;
	GByteArray *der = NULL;
	gchar *copy;

	if (len > 0 && (guint8) text[0] == 0x30)
		return g_bytes_ref (data);

	copy = g_strndup (text, len);
	pem = strstr (copy, "-----BEGIN CERTIFICATE-----") ? g_tls_certificate_new_from_pem (copy, -1, NULL) : NULL;
	g_free (copy);
	if (!pem)
		return NULL;
	g_object_get (pem, "certificate", &der, NULL);
	g_object_unref (pem);

	return der ? g_byte_array_free_to_bytes (der) : NULL;
}

/* The issuer of the certificate @der from its caIssuers URL, cached */
static GBytes *
aia_issuer (GBytes *der,
	    GCancellable *cancellable)
{
	gsize len;
	const guint8 *data = g_bytes_get_data (der, &len);
	gchar *url = aia_ca_issuers_url (data, len);
	GBytes *issuer = NULL, *fetched;

	if (!url)
		return NULL;

	G_LOCK (aia_cache);
	if (aia_cache)
		issuer = g_hash_table_lookup (aia_cache, url);
	if (issuer)
		g_bytes_ref (issuer);
	G_UNLOCK (aia_cache);

	if (!issuer && (fetched = aia_fetch (url, cancellable)) != NULL) {
		issuer = aia_der (fetched);
		g_bytes_unref (fetched);
		g_debug ("issuer certificate from %s: %s", url, issuer ? "fetched" : "not a certificate");
		if (issuer) {
			G_LOCK (aia_cache);
			if (!aia_cache)
				aia_cache = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, (GDestroyNotify) g_bytes_unref);
			g_hash_table_replace (aia_cache, g_strdup (url), g_bytes_ref (issuer));
			G_UNLOCK (aia_cache);
		}
	}
	g_free (url);

	return issuer;
}

/* A GTlsCertificate of @ders[0] with the issuers @ders[1..] */
static GTlsCertificate *
aia_chain (GPtrArray *ders)
{
	GType type = g_tls_backend_get_certificate_type (g_tls_backend_get_default ());
	GTlsCertificate *chain = NULL;
	guint ii;

	for (ii = ders->len; ii > 0; ii--) {
		GBytes *der = ders->pdata[ii - 1];
		GByteArray *array = g_byte_array_new ();
		GTlsCertificate *cert;

		g_byte_array_append (array, g_bytes_get_data (der, NULL), g_bytes_get_size (der));
		cert = g_initable_new (type, NULL, NULL, "certificate", array, "issuer", chain, NULL);
		g_byte_array_unref (array);
		g_clear_object (&chain);
		if (!cert)
			return NULL;
		chain = cert;
	}

	return chain;
}

gchar *
e_gw_certificate_fingerprint (GTlsCertificate *certificate)
{
	GByteArray *der = NULL;
	gchar *fingerprint;

	g_object_get (certificate, "certificate", &der, NULL);
	if (!der)
		return g_strdup ("");
	fingerprint = g_compute_checksum_for_data (G_CHECKSUM_SHA256, der->data, der->len);
	g_byte_array_unref (der);

	return fingerprint;
}

gchar *
e_gw_certificate_fingerprint_from_pem (const gchar *pem)
{
	GTlsCertificate *certificate = pem ? g_tls_certificate_new_from_pem (pem, -1, NULL) : NULL;
	gchar *fingerprint;

	if (!certificate)
		return NULL;
	fingerprint = e_gw_certificate_fingerprint (certificate);
	g_object_unref (certificate);

	return fingerprint;
}

gboolean
e_gw_certificate_trusted_with_issuers (GTlsCertificate *certificate,
				       GTlsCertificateFlags errors,
				       const gchar *host,
				       GCancellable *cancellable)
{
	GTlsDatabase *database = g_tls_backend_get_default_database (g_tls_backend_get_default ());
	GSocketConnectable *identity;
	GPtrArray *ders;
	GByteArray *leaf = NULL;
	gboolean trusted = FALSE;
	guint step;

	/* Only an unknown issuer can be helped */
	if (!database || errors != G_TLS_CERTIFICATE_UNKNOWN_CA) {
		g_clear_object (&database);
		return FALSE;
	}

	g_object_get (certificate, "certificate", &leaf, NULL);
	if (!leaf) {
		g_object_unref (database);
		return FALSE;
	}

	identity = g_network_address_new (host, 0);
	ders = g_ptr_array_new_with_free_func ((GDestroyNotify) g_bytes_unref);
	g_ptr_array_add (ders, g_byte_array_free_to_bytes (leaf));

	for (step = 0; step < AIA_MAX_STEPS && !trusted; step++) {
		GBytes *issuer = aia_issuer (ders->pdata[ders->len - 1], cancellable);
		GTlsCertificate *chain;

		if (!issuer)
			break;
		g_ptr_array_add (ders, issuer);

		chain = aia_chain (ders);
		if (chain) {
			trusted = g_tls_database_verify_chain (database, chain, G_TLS_DATABASE_PURPOSE_AUTHENTICATE_SERVER,
				identity, NULL, G_TLS_DATABASE_VERIFY_NONE, cancellable, NULL) == 0;
			g_object_unref (chain);
		}
	}

	g_debug ("certificate of %s %s with %u fetched issuer(s)", host, trusted ? "trusted" : "not trusted", ders->len - 1);
	g_ptr_array_unref (ders);
	g_object_unref (identity);
	g_object_unref (database);

	return trusted;
}

/* Only called for certificates GIO does not trust */
static gboolean
accept_certificate_cb (SoupMessage *message,
		       GTlsCertificate *certificate,
		       GTlsCertificateFlags errors,
		       EGwConnection *cnc)
{
	if (!cnc->verify_ssl)
		return TRUE;

	/* Asked once per connection, not for every request */
	if (cnc->accepted_certificate && g_tls_certificate_is_same (cnc->accepted_certificate, certificate))
		return TRUE;

	if (e_gw_certificate_signed_by_user_ca (certificate, cnc->host) ||
	    e_gw_certificate_trusted_with_issuers (certificate, errors, cnc->host, NULL)) {
		g_set_object (&cnc->accepted_certificate, certificate);
		return TRUE;
	}

	g_debug ("certificate not trusted by the system (flags 0x%x), asking", errors);
	if (cnc->certificate_func && cnc->certificate_func (cnc, certificate, errors, cnc->certificate_data)) {
		g_set_object (&cnc->accepted_certificate, certificate);
		return TRUE;
	}

	/* For the trust prompt of EDS, which wants the certificate as PEM */
	g_clear_pointer (&cnc->refused_pem, g_free);
	g_object_get (certificate, "certificate-pem", &cnc->refused_pem, NULL);
	cnc->refused_errors = errors;

	return FALSE;
}

static SoupMessage *
new_message (EGwConnection *cnc,
	     const gchar *method,
	     const gchar *url)
{
	SoupMessage *message = soup_message_new (method, url);

	if (message)
		g_signal_connect (message, "accept-certificate", G_CALLBACK (accept_certificate_cb), cnc);

	return message;
}

static gboolean
bytes_contain_xml (GBytes *bytes)
{
	gsize size;
	const gchar *data = g_bytes_get_data (bytes, &size);

	return data && memchr (data, '<', size);
}

/* Parses a SOAP response. Returns NULL with @error set when the document is
 * unusable; otherwise the response and its status in @code / @description. */
static EGwResponse *
parse_response (GBytes *bytes,
		gint64 *code,
		gchar **description,
		GError **error)
{
	gsize size;
	const gchar *data = g_bytes_get_data (bytes, &size);
	const gchar *start = data ? memchr (data, '<', size) : NULL;
	EGwResponse *response;
	xmlNode *body, *node;
	gchar *code_text;

	if (!start) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_EMPTY, _("Empty document"));
		return NULL;
	}

	response = g_new0 (EGwResponse, 1);
	response->doc = xmlReadMemory (start, size - (start - data), NULL, "UTF-8", XML_PARSE_NONET);
	body = response->doc ? e_gw_xml_find (xmlDocGetRootElement (response->doc), "Body") : NULL;
	node = e_gw_xml_first_child (body, NULL);
	if (!node) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_EMPTY, _("XML decoding error: no SOAP body"));
		e_gw_response_free (response);
		return NULL;
	}
	response->node = node;

	if (g_strcmp0 ((const gchar *) node->name, "Fault") == 0) {
		gchar *fault = e_gw_xml_dup_text (node, "faultstring");

		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, fault ? fault : _("SOAP fault"));
		g_free (fault);
		e_gw_response_free (response);
		return NULL;
	}

	code_text = e_gw_xml_dup_text (node, "status/code");
	if (!code_text || !*code_text || !g_ascii_string_to_signed (code_text, 10, G_MININT32, G_MAXINT32, code, NULL)) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("XML decoding error: no status"));
		g_free (code_text);
		e_gw_response_free (response);
		return NULL;
	}
	g_free (code_text);

	*description = e_gw_xml_dup_text (node, "status/description");

	return response;
}

/* The POA leaves the description empty for some common errors */
static const gchar *
describe_status (gint64 code)
{
	switch (code) {
	case E_GW_ERROR_INVALID_PASSWORD:
		return _("The password is not correct");
	case E_GW_ERROR_UNKNOWN_USER:
		return _("The user was not found on the post office");
	case E_GW_ERROR_INVALID_SESSION:
		return _("The session with the server is no longer valid");
	default:
		return _("**No Error Description given**");
	}
}

/* One request without session recovery. A GroupWise status other than 0
 * fails; the response is then handed out in @failed_response if requested. */

/* Whether the post office takes a connection at all, within REACH_TIMEOUT */
static gboolean
check_reachable (EGwConnection *cnc,
		 GCancellable *cancellable,
		 GError **error)
{
	GSocketClient *client = g_socket_client_new ();
	GSocketConnection *connection;
	GError *local_error = NULL;

	g_socket_client_set_timeout (client, REACH_TIMEOUT);
	connection = g_socket_client_connect_to_host (client, cnc->host, cnc->port, cancellable, &local_error);
	g_object_unref (client);
	if (connection) {
		g_io_stream_close (G_IO_STREAM (connection), NULL, NULL);
		g_object_unref (connection);
		return TRUE;
	}

	if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
		g_propagate_error (error, local_error);
	} else {
		g_debug ("%s:%u not reachable: %s", cnc->host, cnc->port, local_error->message);
		g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION,
			_("The server %s cannot be reached: %s"), cnc->host, local_error->message);
		g_error_free (local_error);
	}

	return FALSE;
}

static EGwResponse *
post_request_once (EGwConnection *cnc,
	      const gchar *action,
	      const gchar *inner_xml,
	      const gchar *raw_body,
	      gboolean with_session,
	      EGwResponse **failed_response,
	      GCancellable *cancellable,
	      GError **error)
{
	GString *envelope;
	GBytes *payload, *bytes = NULL;
	gchar *soap_action;
	gboolean flipped = FALSE;
	EGwResponse *response;
	gint64 code = 0;
	gchar *description = NULL;

	if (raw_body) {
		/* A complete, ready-made envelope (used for the Advanced
		 * Authentication login, which needs the modern namespaces). */
		envelope = g_string_new (raw_body);
	} else {
		envelope = g_string_new (ENVELOPE_START);
		if (with_session && cnc->session)
			e_gw_xml_add_leaf (envelope, "session", cnc->session);
		g_string_append (envelope, ENVELOPE_BODY);
		g_string_append_printf (envelope, "<%sRequest>%s</%sRequest>", action, inner_xml ? inner_xml : "", action);
		g_string_append (envelope, ENVELOPE_END);
	}
	payload = g_string_free_to_bytes (envelope);
	soap_action = g_strconcat (action, "Request", NULL);

	while (TRUE) {
		gchar *url = build_url (cnc, "soap");
		SoupMessage *message = new_message (cnc, SOUP_METHOD_POST, url);
		GError *local_error = NULL;
		guint status;

		if (!message) {
			g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION, _("Invalid server address %s"), url);
			g_free (url);
			break;
		}

		/* A POST must not silently turn into a GET on redirects */
		soup_message_add_flags (message, SOUP_MESSAGE_NO_REDIRECT);
		soup_message_headers_append (soup_message_get_request_headers (message), "SOAPAction", soap_action);
		soup_message_set_request_body_from_bytes (message, "text/xml; charset=utf-8", payload);

		bytes = soup_session_send_and_read (cnc->soup, message, cancellable, &local_error);
		status = soup_message_get_status (message);

		if (!bytes && !cnc->use_ssl && !flipped &&
		    g_error_matches (local_error, SOUP_SESSION_ERROR, SOUP_SESSION_ERROR_PARSING)) {
			/* A POA that requires SSL answers plain http with a TLS alert
			 * in front of its redirect, which is no valid HTTP response */
			cnc->use_ssl = TRUE;
			flipped = TRUE;
			g_clear_error (&local_error);
			g_object_unref (message);
			g_free (url);
			continue;
		} else if (!bytes) {
			if (g_error_matches (local_error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
				g_propagate_error (error, local_error);
			else {
				g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION,
					_("Error connecting to %s: %s"), url, local_error->message);
				g_error_free (local_error);
			}
		} else if (SOUP_STATUS_IS_REDIRECTION (status) && !flipped && !cnc->use_ssl) {
			/* The POA answers plain http with a redirect if it wants SSL */
			cnc->use_ssl = TRUE;
			flipped = TRUE;
			g_clear_pointer (&bytes, g_bytes_unref);
			g_object_unref (message);
			g_free (url);
			continue;
		} else if (SOUP_STATUS_IS_REDIRECTION (status) && cnc->use_ssl) {
			/* Never from SSL to plain http on the server's word: the
			 * next request would carry the password unencrypted */
			g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION,
				_("The server %s wants to switch to an unencrypted connection, which is not done for the password's sake"),
				cnc->host);
			g_clear_pointer (&bytes, g_bytes_unref);
		} else if (status != SOUP_STATUS_OK && !bytes_contain_xml (bytes)) {
			g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION, _("HTTP %u %s"),
				status, soup_message_get_reason_phrase (message));
			g_clear_pointer (&bytes, g_bytes_unref);
		}

		g_object_unref (message);
		g_free (url);
		break;
	}

	g_bytes_unref (payload);
	g_free (soap_action);

	if (!bytes)
		return NULL;

	response = parse_response (bytes, &code, &description, error);
	g_bytes_unref (bytes);

	if (response && code != 0) {
		g_set_error_literal (error, E_GW_ERROR, (gint) code,
			description && *description ? description : describe_status (code));
		if (failed_response)
			*failed_response = response;
		else
			e_gw_response_free (response);
		response = NULL;
	}
	g_free (description);

	return response;
}

/* The POA now and then answers with an empty or truncated document; the
 * request is simply sent again (gwapi/gac do the same, up to 5 times). */
#define MAX_ATTEMPTS 5

static EGwResponse *
post_request (EGwConnection *cnc,
	      const gchar *action,
	      const gchar *inner_xml,
	      gboolean with_session,
	      EGwResponse **failed_response,
	      GCancellable *cancellable,
	      GError **error)
{
	GError *local_error = NULL;
	EGwResponse *response = NULL;
	guint attempt;

	for (attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {
		g_clear_error (&local_error);
		response = post_request_once (cnc, action, inner_xml, NULL, with_session, failed_response, cancellable, &local_error);

		if (response || !g_error_matches (local_error, E_GW_ERROR, E_GW_ERROR_EMPTY) ||
		    g_cancellable_is_cancelled (cancellable))
			break;
	}

	/* G_MESSAGES_DEBUG=evolution-groupwise; never shows request contents (passwords) */
	if (local_error)
		g_debug ("%s %s://%s:%u: error %d: %s (%u attempts)", action, cnc->use_ssl ? "https" : "http",
			cnc->host, cnc->port, local_error->code, local_error->message, MIN (attempt, MAX_ATTEMPTS));
	else
		g_debug ("%s %s://%s:%u: ok", action, cnc->use_ssl ? "https" : "http", cnc->host, cnc->port);

	if (local_error)
		g_propagate_error (error, local_error);

	return response;
}

#define GW_NS_WSDL "http://schemas.novell.com/2005/01/GroupWise/groupwise.wsdl"
#define GW_NS_TYPES "http://schemas.novell.com/2005/01/GroupWise/types"

/* Sends a ready-made login envelope (modern namespaces), again on an empty
 * answer like post_request(). On a GroupWise error the answer is handed out
 * in failed_response (it may name the user's post office). */
static EGwResponse *
post_raw_login (EGwConnection *cnc,
		const gchar *what,
		const gchar *body,
		EGwResponse **failed_response,
		GCancellable *cancellable,
		GError **error)
{
	EGwResponse *response = NULL;
	GError *local_error = NULL;
	guint attempt;

	for (attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {
		g_clear_error (&local_error);
		if (failed_response && *failed_response)
			g_clear_pointer (failed_response, e_gw_response_free);
		response = post_request_once (cnc, "login", NULL, body, FALSE, failed_response, cancellable, &local_error);
		if (response || !g_error_matches (local_error, E_GW_ERROR, E_GW_ERROR_EMPTY) ||
		    g_cancellable_is_cancelled (cancellable))
			break;
	}

	/* G_MESSAGES_DEBUG=evolution-groupwise; never shows request contents */
	if (local_error) {
		g_debug ("%s %s://%s:%u: error %d: %s", what, cnc->use_ssl ? "https" : "http",
			cnc->host, cnc->port, local_error->code, local_error->message);
		g_propagate_error (error, local_error);
	} else {
		g_debug ("%s %s://%s:%u: ok", what, cnc->use_ssl ? "https" : "http", cnc->host, cnc->port);
	}

	return response;
}

/* The tail every login request shares: API version, application, flags */
static void
append_login_tail (GString *body)
{
	/* The API version the POA answers in (without one: the oldest): the
	 * one GroupWise 26 uses itself (GroupWise Web). $GROUPWISE_SOAP_VERSION
	 * sets another one for experiments, an empty value sends none. */
	const gchar *version = g_getenv ("GROUPWISE_SOAP_VERSION");
	const gchar *application = g_getenv ("GROUPWISE_SOAP_APPLICATION");

	if (!version)
		version = E_GW_SOAP_VERSION;
	if (*version)
		e_gw_xml_add_leaf (body, "ns1:version", version);
	e_gw_xml_add_leaf (body, "ns1:application", application && *application ? application : APPLICATION);
	e_gw_xml_add_bool (body, "ns1:userid", TRUE);
	e_gw_xml_add_bool (body, "ns1:system", TRUE);
	g_string_append (body, "</ns1:loginRequest></SOAP-ENV:Body></SOAP-ENV:Envelope>");
}

/* The password (or proxy) login, in the modern SOAP namespaces as GroupWise
 * Web sends it. Not in the connection's legacy NCSP envelope: a post office
 * with Advanced Authentication takes a legacy client for one that cannot do
 * the OAuth hand-over, so for a user with a smartphone chain it pushes that
 * chain itself and holds the login until the phone answers. Every one of the
 * several logins Evolution makes then sends a push, and the chain chooser of
 * the identity provider is never offered. In the modern form the post office
 * answers at once, with the hand-over data. The caller wipes the result. */
static GString *
build_password_login (EGwConnection *cnc)
{
	GString *body = g_string_new (
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
		"<SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://schemas.xmlsoap.org/soap/envelope/\">"
		"<SOAP-ENV:Header/><SOAP-ENV:Body>"
		"<ns1:loginRequest xmlns:ns1=\"" GW_NS_WSDL "\">");

	g_string_append_printf (body,
		"<ns1:auth xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\""
		" xmlns:ns2=\"" GW_NS_TYPES "\" xsi:type=\"%s\">",
		cnc->proxy ? "Proxy" : "PlainText");
	e_gw_xml_add_leaf (body, "ns2:username", cnc->login_user);
	e_gw_xml_add_leaf (body, "ns2:password", cnc->login_password);
	if (cnc->proxy)
		e_gw_xml_add_leaf (body, "ns2:proxy", cnc->proxy);
	g_string_append (body, "</ns1:auth>");
	append_login_tail (body);

	return body;
}

/* The Advanced Authentication (MFA) login: a second login that carries the
 * OAuth2 access token obtained for the second factor. GroupWise Web sends
 * this with the modern SOAP namespaces, so a ready-made envelope is used
 * (raw_body) instead of the connection's usual one. SSL is already on from
 * the preceding password login. The token is secret and is wiped afterwards. */
static EGwResponse *
post_aa_login (EGwConnection *cnc,
	       const gchar *username,
	       const gchar *token,
	       GCancellable *cancellable,
	       GError **error)
{
	GString *body;
	gchar *esc_user, *esc_token;
	EGwResponse *response = NULL;

	esc_user = g_markup_escape_text (username ? username : "", -1);
	esc_token = g_markup_escape_text (token ? token : "", -1);

	body = g_string_new (
		"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
		"<SOAP-ENV:Envelope xmlns:SOAP-ENV=\"http://schemas.xmlsoap.org/soap/envelope/\">"
		"<SOAP-ENV:Header/><SOAP-ENV:Body>"
		"<ns1:loginRequest xmlns:ns1=\"" GW_NS_WSDL "\">"
		"<ns1:auth xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" xsi:type=\"AdvancedAuthentication\">");
	g_string_append_printf (body,
		"<ns2:username xmlns:ns2=\"" GW_NS_TYPES "\">%s</ns2:username>"
		"<ns2:token xmlns:ns2=\"" GW_NS_TYPES "\">%s</ns2:token>",
		esc_user, esc_token);
	g_string_append (body, "</ns1:auth>");
	append_login_tail (body);

	g_free (esc_user);

	response = post_raw_login (cnc, "AdvancedAuthentication login", body->str, NULL, cancellable, error);

	/* The token is part of the request; do not leave it in freed memory */
	memset (body->str, 0, body->len);
	g_string_free (body, TRUE);
	memset (esc_token, 0, strlen (esc_token));
	g_free (esc_token);

	return response;
}

static gboolean
login_locked (EGwConnection *cnc,
	      GCancellable *cancellable,
	      GError **error)
{
	GString *body;
	EGwResponse *response = NULL;
	gboolean redirected = FALSE;
	xmlNode *node;

	clear_user_info (cnc);

	body = build_password_login (cnc);

	while (TRUE) {
		EGwResponse *failed = NULL;
		GError *local_error = NULL;
		gchar *ip;

		if (!check_reachable (cnc, cancellable, &local_error)) {
			g_propagate_error (error, local_error);
			break;
		}

		/* Without SSL configured, a POA that requires it only says so in
		 * its answer to the first request; that must not be the login
		 * with the password. A request without anything secret first
		 * switches the connection to SSL then. */
		if (!cnc->use_ssl) {
			EGwResponse *probe = post_request_once (cnc, "getTimestamp", NULL, NULL, FALSE, NULL, cancellable, NULL);

			if (probe)
				e_gw_response_free (probe);
			if (g_cancellable_is_cancelled (cancellable)) {
				g_cancellable_set_error_if_cancelled (cancellable, &local_error);
				g_propagate_error (error, local_error);
				break;
			}
			if (cnc->use_ssl)
				g_debug ("%s:%u requires SSL: switched before the login", cnc->host, cnc->port);
		}

		response = post_raw_login (cnc, "login", body->str, &failed, cancellable, &local_error);
		if (response)
			break;

		/* The user lives on another post office: its POA is named in the response */
		ip = failed ? e_gw_xml_dup_text (e_gw_response_get_node (failed), "redirectToHost/ipAddress") : NULL;
		if (ip && *ip && !redirected) {
			gint64 port = e_gw_xml_get_int (e_gw_response_get_node (failed), "redirectToHost/port", 0);

			g_free (cnc->host);
			cnc->host = ip;
			if (port > 0 && port <= G_MAXUINT16)
				cnc->port = (guint16) port;
			redirected = TRUE;
			e_gw_response_free (failed);
			g_error_free (local_error);
			continue;
		}

		g_free (ip);
		e_gw_response_free (failed);
		g_propagate_error (error, local_error);
		break;
	}

	/* The password is part of the request; do not leave it in freed memory */
	memset (body->str, 0, body->len);
	g_string_free (body, TRUE);

	if (!response)
		return FALSE;

	node = e_gw_response_get_node (response);
	cnc->session = e_gw_xml_dup_text (node, "session");
	if (!cnc->session || !*cnc->session) {
		/* Advanced Authentication (MFA): the post office answers the
		 * password login not with a session but with an OAuth2 redirect
		 * (endpoint/clientid/userid). The token function fetches the
		 * access token (second factor), then a second login carries it. */
		gchar *clientid = e_gw_xml_dup_text (node, "data/clientid");
		gchar *endpoint = e_gw_xml_dup_text (node, "data/endpoint");
		gchar *userid = e_gw_xml_dup_text (node, "data/userid");

		if (clientid && *clientid && endpoint && *endpoint && cnc->aa_token_func) {
			GError *aa_error = NULL;
			gchar *token;

			e_gw_response_free (response);
			response = NULL;

			token = cnc->aa_token_func (cnc, endpoint, clientid, userid, cnc->login_user, cnc->aa_token_data, &aa_error);
			if (!token) {
				clear_user_info (cnc);
				g_free (clientid);
				g_free (endpoint);
				g_free (userid);
				if (aa_error)
					g_propagate_error (error, aa_error);
				else
					g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_NOT_LOGGED_IN,
						_("Advanced Authentication returned no token"));
				return FALSE;
			}

			response = post_aa_login (cnc, cnc->login_user, token, cancellable, error);
			memset (token, 0, strlen (token));
			g_free (token);
			g_free (clientid);
			g_free (endpoint);
			g_free (userid);

			if (!response) {
				clear_user_info (cnc);
				return FALSE;
			}
			node = e_gw_response_get_node (response);
			g_free (cnc->session);
			cnc->session = e_gw_xml_dup_text (node, "session");
		} else {
			gboolean aa_wanted = clientid && *clientid && endpoint && *endpoint;

			g_free (clientid);
			g_free (endpoint);
			g_free (userid);

			if (aa_wanted) {
				/* Advanced Authentication is needed but this
				 * connection has no token function (a headless
				 * back-end): report it so the caller can let the
				 * user interface log in and share the session. */
				g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_ADVANCED_AUTH_REQUIRED,
					_("Advanced Authentication is required"));
				clear_user_info (cnc);
				e_gw_response_free (response);
				return FALSE;
			}
		}
	}
	if (!cnc->session || !*cnc->session) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server returned no session"));
		clear_user_info (cnc);
		e_gw_response_free (response);
		return FALSE;
	}

	cnc->user_name = e_gw_xml_dup_text (node, "userinfo/name");
	cnc->user_email = e_gw_xml_dup_text (node, "userinfo/email");
	cnc->user_id = e_gw_xml_dup_text (node, "userinfo/userid");
	cnc->user_uuid = e_gw_xml_dup_text (node, "userinfo/uuid");
	cnc->server_version = e_gw_xml_dup_text (node, "gwVersion");
	cnc->proxy_rights = cnc->proxy ? e_gw_proxy_rights_from_entry (e_gw_xml_find (node, "entry")) : 0;
	if (cnc->proxy && !cnc->user_email)
		cnc->user_email = e_gw_xml_dup_text (node, "entry/email");
	if (cnc->proxy && !cnc->user_name)
		cnc->user_name = e_gw_xml_dup_text (node, "entry/displayName");

	e_gw_response_free (response);

	return TRUE;
}

/* A lost or timed out session: 59910 on GroupWise 26 (without description);
 * other POAs name the session in the description */
static gboolean
is_session_error (const GError *error)
{
	gchar *lower;
	gboolean result;

	if (!error || error->domain != E_GW_ERROR || error->code < 10000)
		return FALSE;

	if (error->code == E_GW_ERROR_INVALID_SESSION)
		return TRUE;

	lower = g_utf8_strdown (error->message, -1);
	result = strstr (lower, "session") != NULL;
	g_free (lower);

	return result;
}

static void
e_gw_connection_finalize (GObject *object)
{
	EGwConnection *cnc = E_GW_CONNECTION (object);

	clear_user_info (cnc);
	clear_credentials (cnc);
	if (cnc->certificate_destroy)
		cnc->certificate_destroy (cnc->certificate_data);
	if (cnc->aa_token_destroy)
		cnc->aa_token_destroy (cnc->aa_token_data);
	g_clear_object (&cnc->accepted_certificate);
	g_free (cnc->refused_pem);
	g_free (cnc->proxy);
	g_free (cnc->host);
	g_clear_object (&cnc->soup);
	g_rec_mutex_clear (&cnc->lock);

	G_OBJECT_CLASS (e_gw_connection_parent_class)->finalize (object);
}

static void
e_gw_connection_class_init (EGwConnectionClass *class)
{
	GObjectClass *object_class = G_OBJECT_CLASS (class);

	object_class->finalize = e_gw_connection_finalize;
}

static void
e_gw_connection_init (EGwConnection *cnc)
{
	g_rec_mutex_init (&cnc->lock);
	cnc->verify_ssl = TRUE;
	cnc->soup = soup_session_new_with_options (
		"timeout", DEFAULT_TIMEOUT,
		"user-agent", "evolution-groupwise/" PACKAGE_VERSION,
		NULL);
}

EGwConnection *
e_gw_connection_new (const gchar *host,
		     guint16 port,
		     gboolean use_ssl)
{
	EGwConnection *cnc;

	g_return_val_if_fail (host != NULL, NULL);

	cnc = g_object_new (E_TYPE_GW_CONNECTION, NULL);
	cnc->host = g_strdup (host);
	cnc->port = port ? port : E_GW_DEFAULT_PORT;
	cnc->use_ssl = use_ssl;

	return cnc;
}

void
e_gw_connection_set_verify_ssl (EGwConnection *cnc,
				gboolean verify)
{
	g_return_if_fail (E_IS_GW_CONNECTION (cnc));

	cnc->verify_ssl = verify;
}

void
e_gw_connection_set_certificate_func (EGwConnection *cnc,
				      EGwCertificateFunc func,
				      gpointer user_data,
				      GDestroyNotify destroy)
{
	g_return_if_fail (E_IS_GW_CONNECTION (cnc));

	if (cnc->certificate_destroy)
		cnc->certificate_destroy (cnc->certificate_data);

	cnc->certificate_func = func;
	cnc->certificate_data = user_data;
	cnc->certificate_destroy = destroy;
}

void
e_gw_connection_set_aa_token_func (EGwConnection *cnc,
				   EGwAaTokenFunc func,
				   gpointer user_data,
				   GDestroyNotify destroy)
{
	g_return_if_fail (E_IS_GW_CONNECTION (cnc));

	if (cnc->aa_token_destroy)
		cnc->aa_token_destroy (cnc->aa_token_data);

	cnc->aa_token_func = func;
	cnc->aa_token_data = user_data;
	cnc->aa_token_destroy = destroy;
}

void
e_gw_connection_set_timeout (EGwConnection *cnc,
			     guint seconds)
{
	g_return_if_fail (E_IS_GW_CONNECTION (cnc));

	g_object_set (cnc->soup, "timeout", seconds, NULL);
}

const gchar *
e_gw_connection_get_host (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->host;
}

guint16
e_gw_connection_get_port (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), 0);

	return cnc->port;
}

gboolean
e_gw_connection_get_use_ssl (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), FALSE);

	return cnc->use_ssl;
}

void
e_gw_connection_set_proxy (EGwConnection *cnc,
			   const gchar *email)
{
	g_return_if_fail (E_IS_GW_CONNECTION (cnc));

	g_rec_mutex_lock (&cnc->lock);
	g_free (cnc->proxy);
	cnc->proxy = email && *email ? g_strdup (email) : NULL;
	g_rec_mutex_unlock (&cnc->lock);
}

const gchar *
e_gw_connection_get_proxy (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->proxy;
}

EGwProxyRights
e_gw_connection_get_proxy_rights (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), 0);

	return cnc->proxy_rights;
}

void
e_gw_proxy_user_free (EGwProxyUser *user)
{
	if (!user)
		return;

	g_free (user->uuid);
	g_free (user->email);
	g_free (user->display_name);
	g_free (user);
}

GPtrArray *
e_gw_connection_get_proxy_users_sync (EGwConnection *cnc,
				      GCancellable *cancellable,
				      GError **error)
{
	EGwResponse *response;
	GPtrArray *users;
	xmlNode *node;

	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	response = e_gw_connection_call_sync (cnc, "getProxyList", NULL, cancellable, error);
	if (!response)
		return NULL;

	users = g_ptr_array_new_with_free_func ((GDestroyNotify) e_gw_proxy_user_free);
	node = e_gw_xml_find (e_gw_response_get_node (response), "proxies");
	for (node = e_gw_xml_first_child (node, "proxy"); node; node = e_gw_xml_next_sibling (node, "proxy")) {
		EGwProxyUser *user = g_new0 (EGwProxyUser, 1);

		user->uuid = e_gw_xml_dup_text (node, "uuid");
		user->email = e_gw_xml_dup_text (node, "email");
		user->display_name = e_gw_xml_dup_text (node, "displayName");
		if (user->uuid && *user->uuid && user->email && *user->email) {
			if (!user->display_name || !*user->display_name) {
				g_free (user->display_name);
				user->display_name = g_strdup (user->email);
			}
			g_ptr_array_add (users, user);
		} else {
			e_gw_proxy_user_free (user);
		}
	}
	e_gw_response_free (response);

	return users;
}

GHashTable *
e_gw_connection_get_proxy_list_sync (EGwConnection *cnc,
				     GCancellable *cancellable,
				     GError **error)
{
	GPtrArray *users;
	GHashTable *proxies;
	guint ii;

	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	users = e_gw_connection_get_proxy_users_sync (cnc, cancellable, error);
	if (!users)
		return NULL;

	proxies = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
	for (ii = 0; ii < users->len; ii++) {
		EGwProxyUser *user = g_ptr_array_index (users, ii);

		g_hash_table_insert (proxies, g_strdup (user->uuid), g_strdup (user->email));
	}
	g_ptr_array_unref (users);

	return proxies;
}

gboolean
e_gw_connection_login_sync (EGwConnection *cnc,
			    const gchar *user,
			    const gchar *password,
			    GCancellable *cancellable,
			    GError **error)
{
	gboolean success;

	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), FALSE);
	g_return_val_if_fail (user != NULL, FALSE);

	/* No trusted-application login: it would open every mailbox of the post office */
	if (!password || !*password) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_NO_PASSWORD, _("A password is required"));
		return FALSE;
	}

	g_rec_mutex_lock (&cnc->lock);

	clear_credentials (cnc);
	cnc->login_user = g_strdup (user);
	cnc->login_password = g_strdup (password);

	success = login_locked (cnc, cancellable, error);
	if (!success)
		clear_credentials (cnc);

	g_rec_mutex_unlock (&cnc->lock);

	return success;
}

/* --- Process-global Advanced-Authentication token cache -----------------
 * The user interface runs the second factor once (one push) and stashes the
 * resulting short-lived access token here, so the in-process camel mail store
 * can log in with it too without a second prompt. Only the user-interface
 * process ever puts a token; the data-server factories get theirs through the
 * credentials channel instead, so their cache stays empty. A token is handed
 * out only inside its validity window. */
static GMutex gw_aa_cache_lock;
static GCond gw_aa_cache_cond;		/* signalled whenever a token is put */
static gchar *gw_aa_cache_key;		/* "host\nuser" the token belongs to */
static gchar *gw_aa_cache_token;
static gint64 gw_aa_cache_stamp_us;	/* g_get_monotonic_time() when put */

#define GW_AA_TOKEN_MAX_AGE_US (110 * G_USEC_PER_SEC)	/* token lives ~120 s */

static gchar *
gw_aa_cache_key_new (const gchar *host,
		     const gchar *user)
{
	return g_strdup_printf ("%s\n%s", host ? host : "", user ? user : "");
}

static void
gw_aa_cache_clear_token (void)
{
	if (gw_aa_cache_token) {
		memset (gw_aa_cache_token, 0, strlen (gw_aa_cache_token));
		g_free (gw_aa_cache_token);
		gw_aa_cache_token = NULL;
	}
	g_clear_pointer (&gw_aa_cache_key, g_free);
}

void
e_gw_connection_aa_token_cache_put (const gchar *host,
				    const gchar *user,
				    const gchar *token)
{
	g_mutex_lock (&gw_aa_cache_lock);
	gw_aa_cache_clear_token ();
	if (token && *token) {
		gw_aa_cache_key = gw_aa_cache_key_new (host, user);
		gw_aa_cache_token = g_strdup (token);
		gw_aa_cache_stamp_us = g_get_monotonic_time ();
		g_cond_broadcast (&gw_aa_cache_cond);
	}
	g_mutex_unlock (&gw_aa_cache_lock);
}

gchar *
e_gw_connection_aa_token_cache_get (const gchar *host,
				    const gchar *user)
{
	gchar *key, *token = NULL;

	g_mutex_lock (&gw_aa_cache_lock);
	key = gw_aa_cache_key_new (host, user);
	if (gw_aa_cache_token && gw_aa_cache_key &&
	    g_strcmp0 (key, gw_aa_cache_key) == 0 &&
	    g_get_monotonic_time () - gw_aa_cache_stamp_us < GW_AA_TOKEN_MAX_AGE_US)
		token = g_strdup (gw_aa_cache_token);
	else if (gw_aa_cache_token)
		gw_aa_cache_clear_token ();	/* expired or for another user */
	g_free (key);
	g_mutex_unlock (&gw_aa_cache_lock);

	return token;
}

gchar *
e_gw_connection_aa_token_cache_wait (const gchar *host,
				     const gchar *user,
				     guint timeout_ms,
				     GCancellable *cancellable)
{
	gchar *key, *token = NULL;
	gint64 deadline = g_get_monotonic_time () + (gint64) timeout_ms * 1000;

	g_mutex_lock (&gw_aa_cache_lock);
	key = gw_aa_cache_key_new (host, user);

	while (!g_cancellable_is_cancelled (cancellable)) {
		if (gw_aa_cache_token && gw_aa_cache_key &&
		    g_strcmp0 (key, gw_aa_cache_key) == 0 &&
		    g_get_monotonic_time () - gw_aa_cache_stamp_us < GW_AA_TOKEN_MAX_AGE_US) {
			token = g_strdup (gw_aa_cache_token);
			break;
		}
		/* Wait for the next put (user interface completing the prompt),
		 * but wake up regularly so cancellation is honoured. */
		if (!g_cond_wait_until (&gw_aa_cache_cond, &gw_aa_cache_lock,
			MIN (deadline, g_get_monotonic_time () + 250 * 1000)) &&
		    g_get_monotonic_time () >= deadline)
			break;	/* timed out */
	}

	g_free (key);
	g_mutex_unlock (&gw_aa_cache_lock);

	return token;
}

gboolean
e_gw_connection_login_aa_token_sync (EGwConnection *cnc,
				     const gchar *user,
				     const gchar *token,
				     GCancellable *cancellable,
				     GError **error)
{
	EGwResponse *response;
	xmlNode *node;

	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), FALSE);

	if (!token || !*token) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_NOT_LOGGED_IN, _("No authentication token"));
		return FALSE;
	}

	g_rec_mutex_lock (&cnc->lock);

	clear_user_info (cnc);
	clear_credentials (cnc);

	/* No password is kept: the second factor was already run in the user
	 * interface. The relogin guard (call_sync) checks login_password, which
	 * stays NULL, so this connection never logs in by itself; a lost session
	 * travels up and the data server asks for a fresh token. */
	cnc->login_user = g_strdup (user);

	response = post_aa_login (cnc, user, token, cancellable, error);
	if (!response) {
		clear_credentials (cnc);
		g_rec_mutex_unlock (&cnc->lock);
		return FALSE;
	}

	node = e_gw_response_get_node (response);
	cnc->session = e_gw_xml_dup_text (node, "session");
	if (!cnc->session || !*cnc->session) {
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server returned no session"));
		clear_user_info (cnc);
		clear_credentials (cnc);
		e_gw_response_free (response);
		g_rec_mutex_unlock (&cnc->lock);
		return FALSE;
	}

	cnc->user_name = e_gw_xml_dup_text (node, "userinfo/name");
	cnc->user_email = e_gw_xml_dup_text (node, "userinfo/email");
	cnc->user_id = e_gw_xml_dup_text (node, "userinfo/userid");
	cnc->user_uuid = e_gw_xml_dup_text (node, "userinfo/uuid");
	cnc->server_version = e_gw_xml_dup_text (node, "gwVersion");

	e_gw_response_free (response);
	g_rec_mutex_unlock (&cnc->lock);

	return TRUE;
}

void
e_gw_connection_logout_sync (EGwConnection *cnc,
			     GCancellable *cancellable)
{
	g_return_if_fail (E_IS_GW_CONNECTION (cnc));

	g_rec_mutex_lock (&cnc->lock);

	if (cnc->session) {
		EGwResponse *response = post_request (cnc, "logout", NULL, TRUE, NULL, cancellable, NULL);

		e_gw_response_free (response);
	}
	clear_user_info (cnc);
	clear_credentials (cnc);

	g_rec_mutex_unlock (&cnc->lock);
}

gboolean
e_gw_connection_is_logged_in (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), FALSE);

	return cnc->session != NULL;
}

const gchar *
e_gw_connection_get_session (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->session;
}

const gchar *
e_gw_connection_get_user_name (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->user_name;
}

const gchar *
e_gw_connection_get_user_email (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->user_email;
}

const gchar *
e_gw_connection_get_user_id (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->user_id;
}

const gchar *
e_gw_connection_get_user_uuid (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->user_uuid;
}

const gchar *
e_gw_connection_get_server_version (EGwConnection *cnc)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);

	return cnc->server_version;
}

EGwResponse *
e_gw_connection_call_sync (EGwConnection *cnc,
			   const gchar *action,
			   const gchar *inner_xml,
			   GCancellable *cancellable,
			   GError **error)
{
	EGwResponse *response;
	GError *local_error = NULL;

	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), NULL);
	g_return_val_if_fail (action != NULL, NULL);

	g_rec_mutex_lock (&cnc->lock);

	if (!cnc->session) {
		g_rec_mutex_unlock (&cnc->lock);
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_NOT_LOGGED_IN, _("Not logged in"));
		return NULL;
	}

	response = post_request (cnc, action, inner_xml, TRUE, NULL, cancellable, &local_error);

	/* One new login if the POA dropped the session */
	if (!response && cnc->login_password && is_session_error (local_error)) {
		g_clear_error (&local_error);
		if (login_locked (cnc, cancellable, &local_error))
			response = post_request (cnc, action, inner_xml, TRUE, NULL, cancellable, &local_error);
	}

	g_rec_mutex_unlock (&cnc->lock);

	if (local_error)
		g_propagate_error (error, local_error);

	return response;
}

/* One streaming download; @retry is set when a new login may help. */
static gboolean
download_once (EGwConnection *cnc,
	       const gchar *id,
	       gboolean as_mime,
	       GOutputStream *output,
	       gboolean *retry,
	       GCancellable *cancellable,
	       GError **error)
{
	gchar *url, *escaped_session, *escaped_id;
	SoupMessage *message;
	GInputStream *input;
	gboolean success = FALSE;
	guint status;

	*retry = FALSE;

	escaped_session = g_uri_escape_string (cnc->session, NULL, FALSE);
	escaped_id = g_uri_escape_string (id, NULL, FALSE);
	url = g_strdup_printf ("%s://%s:%u/attachment?session=%s&id=%s%s",
		cnc->use_ssl ? "https" : "http", cnc->host, cnc->port,
		escaped_session, escaped_id, as_mime ? "&mime=1" : "");
	g_free (escaped_session);
	g_free (escaped_id);

	message = new_message (cnc, SOUP_METHOD_GET, url);
	if (!message) {
		g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION, _("Invalid server address %s"), url);
		g_free (url);
		return FALSE;
	}

	input = soup_session_send (cnc->soup, message, cancellable, error);
	status = soup_message_get_status (message);
	g_debug ("download %s%s: HTTP %u%s%s", id, as_mime ? " (mime)" : "", status,
		!input && error && *error ? ", " : "", !input && error && *error ? (*error)->message : "");

	if (!input) {
		/* the error from libsoup is descriptive enough */
	} else if (status == SOUP_STATUS_OK) {
		success = g_output_stream_splice (output, input, G_OUTPUT_STREAM_SPLICE_CLOSE_SOURCE,
			cancellable, error) >= 0;
	} else {
		/* GroupWise errors come as HTTP 400 with the code in a header */
		const gchar *gw_code = soup_message_headers_get_one (
			soup_message_get_response_headers (message), "X-GWError-Code");
		gchar *end = NULL;
		gint64 code = 0;

		/* Real POAs send it in hex ("0xEA02"); base 0 accepts decimal as well */
		if (gw_code)
			code = g_ascii_strtoll (gw_code, &end, 0);

		if (gw_code && end && end != gw_code && *end == '\0' && code > 0 && code <= G_MAXINT32) {
			g_set_error (error, E_GW_ERROR, (gint) code, _("Cannot download %s"), id);
			*retry = code == E_GW_ERROR_INVALID_SESSION;
		} else {
			g_set_error (error, E_GW_ERROR, E_GW_ERROR_CONNECTION, _("HTTP %u %s"),
				status, soup_message_get_reason_phrase (message));
		}
		g_input_stream_close (input, NULL, NULL);
	}

	g_clear_object (&input);
	g_object_unref (message);
	g_free (url);

	return success;
}

gboolean
e_gw_connection_download_sync (EGwConnection *cnc,
			       const gchar *id,
			       gboolean as_mime,
			       GOutputStream *output,
			       GCancellable *cancellable,
			       GError **error)
{
	GError *local_error = NULL;
	gboolean success, retry;

	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), FALSE);
	g_return_val_if_fail (id != NULL, FALSE);
	g_return_val_if_fail (G_IS_OUTPUT_STREAM (output), FALSE);

	g_rec_mutex_lock (&cnc->lock);

	if (!cnc->session) {
		g_rec_mutex_unlock (&cnc->lock);
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_NOT_LOGGED_IN, _("Not logged in"));
		return FALSE;
	}

	success = download_once (cnc, id, as_mime, output, &retry, cancellable, &local_error);

	/* A lost session: log in again once */
	if (!success && retry && cnc->login_password) {
		GError *login_error = NULL;

		if (login_locked (cnc, cancellable, &login_error)) {
			g_clear_error (&local_error);
			success = download_once (cnc, id, as_mime, output, &retry, cancellable, &local_error);
		} else {
			g_clear_error (&local_error);
			local_error = login_error;
		}
	}

	g_rec_mutex_unlock (&cnc->lock);

	if (local_error)
		g_propagate_error (error, local_error);

	return success;
}

EGwResponse *
e_gw_connection_get_items_sync (EGwConnection *cnc,
				const gchar *container,
				const gchar *view,
				const gchar *filter_xml,
				gint count,
				GCancellable *cancellable,
				GError **error)
{
	GString *inner = g_string_new (NULL);
	EGwResponse *response;

	e_gw_xml_add_leaf (inner, "container", container);
	if (view)
		e_gw_xml_add_leaf (inner, "view", view);
	if (filter_xml)
		g_string_append (inner, filter_xml);
	e_gw_xml_add_int (inner, "count", count < 0 ? -1 : count);

	response = e_gw_connection_call_sync (cnc, "getItems", inner->str, cancellable, error);
	g_string_free (inner, TRUE);

	return response;
}

EGwResponse *
e_gw_connection_get_item_sync (EGwConnection *cnc,
			       const gchar *id,
			       const gchar *view,
			       GCancellable *cancellable,
			       GError **error)
{
	GString *inner = g_string_new (NULL);
	EGwResponse *response;

	e_gw_xml_add_leaf (inner, "id", id);
	if (view)
		e_gw_xml_add_leaf (inner, "view", view);

	response = e_gw_connection_call_sync (cnc, "getItem", inner->str, cancellable, error);
	g_string_free (inner, TRUE);

	return response;
}

gboolean
e_gw_connection_foreach_item_sync (EGwConnection *cnc,
				   const gchar *container,
				   const gchar *view,
				   const gchar *filter_xml,
				   guint page_size,
				   EGwItemFunc func,
				   gpointer user_data,
				   GCancellable *cancellable,
				   GError **error)
{
	GString *inner = g_string_new (NULL);
	EGwResponse *response;
	gchar *cursor;
	gboolean answered, success = TRUE;

	g_return_val_if_fail (container != NULL, FALSE);
	g_return_val_if_fail (func != NULL, FALSE);

	/* The cursor lives in the POA session: no re-login may happen in between */
	g_rec_mutex_lock (&cnc->lock);

	e_gw_xml_add_leaf (inner, "container", container);
	if (view)
		e_gw_xml_add_leaf (inner, "view", view);
	if (filter_xml)
		g_string_append (inner, filter_xml);

	{
		GError *local_error = NULL;

		response = e_gw_connection_call_sync (cnc, "createCursor", inner->str, cancellable, &local_error);

		/* Search result folders have no cursors (GroupWise 26.2: 59916):
		 * all items in one response */
		if (g_error_matches (local_error, E_GW_ERROR, E_GW_ERROR_NOT_SUPPORTED)) {
			xmlNode *item;

			g_clear_error (&local_error);
			response = e_gw_connection_call_sync (cnc, "getItems", inner->str, cancellable, error);
			success = response != NULL;
			item = response ? e_gw_xml_find (e_gw_response_get_node (response), "items") : NULL;
			for (item = e_gw_xml_first_child (item, "item"); item && success; item = e_gw_xml_next_sibling (item, "item"))
				success = func (item, user_data);
			e_gw_response_free (response);
			g_string_free (inner, TRUE);
			g_rec_mutex_unlock (&cnc->lock);
			return success;
		}
		if (local_error)
			g_propagate_error (error, local_error);
	}
	answered = response != NULL;
	cursor = answered ? e_gw_xml_dup_text (e_gw_response_get_node (response), "cursor") : NULL;
	e_gw_response_free (response);

	if (!cursor || !*cursor) {
		/* Special containers (TeamWorks) accept the request without a
		 * cursor and hold no items */
		gboolean empty = answered;

		g_free (cursor);
		g_string_free (inner, TRUE);
		g_rec_mutex_unlock (&cnc->lock);
		return empty;
	}

	while (success) {
		xmlNode *item;
		guint count = 0;

		g_string_truncate (inner, 0);
		e_gw_xml_add_leaf (inner, "container", container);
		e_gw_xml_add_leaf (inner, "cursor", cursor);
		e_gw_xml_add_bool (inner, "forward", TRUE);
		e_gw_xml_add_leaf (inner, "position", "current");
		e_gw_xml_add_int (inner, "count", page_size ? page_size : 100);

		response = e_gw_connection_call_sync (cnc, "readCursor", inner->str, cancellable, error);
		if (!response) {
			success = FALSE;
			break;
		}

		item = e_gw_xml_find (e_gw_response_get_node (response), "items");
		for (item = e_gw_xml_first_child (item, "item"); item && success; item = e_gw_xml_next_sibling (item, "item")) {
			count++;
			success = func (item, user_data);
		}
		e_gw_response_free (response);

		if (count == 0)
			break;
	}

	g_string_truncate (inner, 0);
	e_gw_xml_add_leaf (inner, "container", container);
	e_gw_xml_add_leaf (inner, "cursor", cursor);
	e_gw_response_free (e_gw_connection_call_sync (cnc, "destroyCursor", inner->str, NULL, NULL));

	g_rec_mutex_unlock (&cnc->lock);

	g_free (cursor);
	g_string_free (inner, TRUE);

	return success;
}

gboolean
e_gw_connection_mark_read_sync (EGwConnection *cnc,
				const gchar * const *ids,
				gboolean read,
				GCancellable *cancellable,
				GError **error)
{
	GString *inner = g_string_new ("<items>");
	EGwResponse *response;
	guint ii;

	for (ii = 0; ids && ids[ii]; ii++)
		e_gw_xml_add_leaf (inner, "item", ids[ii]);
	g_string_append (inner, "</items>");

	response = e_gw_connection_call_sync (cnc, read ? "markRead" : "markUnRead", inner->str, cancellable, error);
	g_string_free (inner, TRUE);

	if (!response)
		return FALSE;

	e_gw_response_free (response);

	return TRUE;
}

EGwResponse *
e_gw_connection_get_quick_messages_sync (EGwConnection *cnc,
					 const gchar *list,
					 const gchar *since,
					 const gchar *container,
					 const gchar *view,
					 gchar **out_server_time,
					 GCancellable *cancellable,
					 GError **error)
{
	GString *inner = g_string_new (NULL);
	EGwResponse *response;

	g_return_val_if_fail (list != NULL, NULL);
	g_return_val_if_fail (since != NULL, NULL);
	g_return_val_if_fail (out_server_time != NULL, NULL);

	e_gw_xml_add_leaf (inner, "list", list);
	e_gw_xml_add_leaf (inner, "startDate", since);
	if (container)
		e_gw_xml_add_leaf (inner, "container", container);
	if (view)
		e_gw_xml_add_leaf (inner, "view", view);

	response = e_gw_connection_call_sync (cnc, "getQuickMessages", inner->str, cancellable, error);
	g_string_free (inner, TRUE);

	*out_server_time = response ? e_gw_xml_dup_text (e_gw_response_get_node (response), "startDate") : NULL;
	if (response && (!*out_server_time || !**out_server_time)) {
		g_clear_pointer (out_server_time, g_free);
		g_clear_pointer (&response, e_gw_response_free);
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server returned no time"));
	}

	return response;
}

gchar *
e_gw_item_id_in_container (const gchar *id,
			   const gchar *container)
{
	const gchar *colon;

	g_return_val_if_fail (id != NULL, NULL);
	g_return_val_if_fail (container != NULL, NULL);

	colon = strchr (id, ':');

	return g_strdup_printf ("%.*s:%s", (gint) (colon ? colon - id : (gssize) strlen (id)), id, container);
}

/* Sends ACTION with the body built by the caller; a call without error */
static gboolean
simple_call (EGwConnection *cnc,
	     const gchar *action,
	     GString *inner,
	     GCancellable *cancellable,
	     GError **error)
{
	EGwResponse *response = e_gw_connection_call_sync (cnc, action, inner->str, cancellable, error);

	g_string_free (inner, TRUE);
	e_gw_response_free (response);

	return response != NULL;
}

static void
add_item_list (GString *inner,
	       const gchar * const *ids)
{
	guint ii;

	g_string_append (inner, "<items>");
	for (ii = 0; ids && ids[ii]; ii++)
		e_gw_xml_add_leaf (inner, "item", ids[ii]);
	g_string_append (inner, "</items>");
}

gboolean
e_gw_connection_move_items_sync (EGwConnection *cnc,
				 const gchar * const *ids,
				 const gchar *container,
				 const gchar *from,
				 GCancellable *cancellable,
				 GError **error)
{
	GString *inner = g_string_new (NULL);
	guint ii;

	g_return_val_if_fail (container != NULL, FALSE);

	for (ii = 0; ids && ids[ii]; ii++) {
		g_string_append (inner, "<item>");
		e_gw_xml_add_leaf (inner, "id", ids[ii]);
		e_gw_xml_add_leaf (inner, "container", container);
		if (from)
			e_gw_xml_add_leaf (inner, "from", from);
		g_string_append (inner, "</item>");
	}

	return simple_call (cnc, "moveItems", inner, cancellable, error);
}

gboolean
e_gw_connection_remove_items_sync (EGwConnection *cnc,
				   const gchar * const *ids,
				   const gchar *container,
				   GCancellable *cancellable,
				   GError **error)
{
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (container != NULL, FALSE);

	/* Without a container the item would leave every folder */
	e_gw_xml_add_leaf (inner, "container", container);
	add_item_list (inner, ids);

	return simple_call (cnc, "removeItems", inner, cancellable, error);
}

gboolean
e_gw_connection_remove_item_sync (EGwConnection *cnc,
				  const gchar *id,
				  GCancellable *cancellable,
				  GError **error)
{
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	e_gw_xml_add_leaf (inner, "id", id);

	return simple_call (cnc, "removeItem", inner, cancellable, error);
}

gboolean
e_gw_connection_purge_sync (EGwConnection *cnc,
			    const gchar * const *ids,
			    GCancellable *cancellable,
			    GError **error)
{
	GString *inner = g_string_new (NULL);

	add_item_list (inner, ids);

	return simple_call (cnc, "purge", inner, cancellable, error);
}

gchar *
e_gw_connection_create_folder_sync (EGwConnection *cnc,
				    const gchar *parent,
				    const gchar *name,
				    GCancellable *cancellable,
				    GError **error)
{
	GString *inner = g_string_new ("<item xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" xsi:type=\"Folder\">");
	EGwResponse *response;
	gchar *raw, *id;

	g_return_val_if_fail (parent != NULL, NULL);
	g_return_val_if_fail (name != NULL, NULL);

	e_gw_xml_add_leaf (inner, "name", name);
	e_gw_xml_add_leaf (inner, "parent", parent);
	g_string_append (inner, "</item>");

	response = e_gw_connection_call_sync (cnc, "createItem", inner->str, cancellable, error);
	g_string_free (inner, TRUE);
	if (!response)
		return NULL;

	raw = e_gw_xml_dup_text (e_gw_response_get_node (response), "id");
	id = raw && *raw ? e_gw_clean_id (raw) : NULL;
	g_free (raw);
	e_gw_response_free (response);

	if (!id)
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server returned no folder ID"));

	return id;
}

gboolean
e_gw_connection_modify_folder_sync (EGwConnection *cnc,
				    const gchar *id,
				    const gchar *new_name,
				    const gchar *new_parent,
				    GCancellable *cancellable,
				    GError **error)
{
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	e_gw_xml_add_leaf (inner, "id", id);
	g_string_append (inner, "<updates><update>");
	if (new_name)
		e_gw_xml_add_leaf (inner, "name", new_name);
	if (new_parent)
		e_gw_xml_add_leaf (inner, "parent", new_parent);
	g_string_append (inner, "</update></updates>");

	return simple_call (cnc, "modifyItem", inner, cancellable, error);
}

gboolean
e_gw_connection_remove_folder_sync (EGwConnection *cnc,
				    const gchar *id,
				    GCancellable *cancellable,
				    GError **error)
{
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	e_gw_xml_add_leaf (inner, "id", id);

	return simple_call (cnc, "removeItem", inner, cancellable, error);
}

gboolean
e_gw_connection_get_refused_certificate (EGwConnection *cnc,
					 gchar **out_pem,
					 GTlsCertificateFlags *out_errors)
{
	g_return_val_if_fail (E_IS_GW_CONNECTION (cnc), FALSE);

	if (!cnc->refused_pem)
		return FALSE;

	if (out_pem)
		*out_pem = g_strdup (cnc->refused_pem);
	if (out_errors)
		*out_errors = cnc->refused_errors;

	return TRUE;
}

gchar *
e_gw_connection_create_item_sync (EGwConnection *cnc,
				  const gchar *item_xml,
				  GCancellable *cancellable,
				  GError **error)
{
	EGwResponse *response;
	gchar *raw, *id;

	g_return_val_if_fail (item_xml != NULL, NULL);

	response = e_gw_connection_call_sync (cnc, "createItem", item_xml, cancellable, error);
	if (!response)
		return NULL;

	raw = e_gw_xml_dup_text (e_gw_response_get_node (response), "id");
	id = raw && *raw ? e_gw_clean_id (raw) : NULL;
	g_free (raw);
	e_gw_response_free (response);

	if (!id)
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server returned no ID"));

	return id;
}

gboolean
e_gw_connection_modify_item_sync (EGwConnection *cnc,
				  const gchar *id,
				  const gchar *updates_xml,
				  GCancellable *cancellable,
				  GError **error)
{
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	e_gw_xml_add_leaf (inner, "id", id);
	g_string_append_printf (inner, "<updates>%s</updates>", updates_xml ? updates_xml : "");
	/* What changes, short: a text part can be long */
	g_debug ("modifyItem %s: %.300s", id, updates_xml ? updates_xml : "");

	return simple_call (cnc, "modifyItem", inner, cancellable, error);
}

gchar *
e_gw_connection_send_item_sync (EGwConnection *cnc,
				const gchar *item_xml,
				GCancellable *cancellable,
				GError **error)
{
	EGwResponse *response;
	gchar *raw, *id;

	g_return_val_if_fail (item_xml != NULL, NULL);

	response = e_gw_connection_call_sync (cnc, "sendItem", item_xml, cancellable, error);
	if (!response)
		return NULL;

	/* The first ID: the item of the sender */
	raw = e_gw_xml_dup_text (e_gw_response_get_node (response), "id");
	id = raw && *raw ? e_gw_clean_id (raw) : NULL;
	g_free (raw);
	e_gw_response_free (response);

	if (!id)
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server returned no ID"));

	return id;
}

gboolean
e_gw_connection_accept_sync (EGwConnection *cnc,
			     const gchar *id,
			     const gchar *accept_level,
			     const gchar *comment,
			     GCancellable *cancellable,
			     GError **error)
{
	const gchar *ids[] = { id, NULL };
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	/* Element order and the empty recurrence element as gwmcp sends them */
	add_item_list (inner, ids);
	e_gw_xml_add_leaf (inner, "comment", comment);
	e_gw_xml_add_leaf (inner, "acceptLevel", accept_level ? accept_level : "Busy");
	e_gw_xml_add_leaf (inner, "recurrenceAllInstances", "");

	return simple_call (cnc, "accept", inner, cancellable, error);
}

gboolean
e_gw_connection_decline_sync (EGwConnection *cnc,
			      const gchar *id,
			      const gchar *comment,
			      GCancellable *cancellable,
			      GError **error)
{
	const gchar *ids[] = { id, NULL };
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	add_item_list (inner, ids);
	e_gw_xml_add_leaf (inner, "comment", comment);
	e_gw_xml_add_leaf (inner, "recurrenceAllInstances", "");

	return simple_call (cnc, "decline", inner, cancellable, error);
}

gboolean
e_gw_connection_delegate_sync (EGwConnection *cnc,
			       const gchar *id,
			       const gchar *comment,
			       const gchar * const *emails,
			       GCancellable *cancellable,
			       GError **error)
{
	GString *inner;
	guint ii;

	g_return_val_if_fail (id != NULL, FALSE);
	g_return_val_if_fail (emails != NULL && emails[0] != NULL, FALSE);

	inner = g_string_new (NULL);
	e_gw_xml_add_leaf (inner, "id", id);
	if (comment && *comment)
		e_gw_xml_add_leaf (inner, "commentToOrganizer", comment);
	g_string_append (inner, "<distribution><recipients>");
	for (ii = 0; emails[ii]; ii++) {
		g_string_append (inner, "<recipient>");
		e_gw_xml_add_leaf (inner, "email", emails[ii]);
		e_gw_xml_add_leaf (inner, "distType", "TO");
		g_string_append (inner, "</recipient>");
	}
	g_string_append (inner, "</recipients></distribution>");

	return simple_call (cnc, "delegate", inner, cancellable, error);
}

gboolean
e_gw_connection_retract_sync (EGwConnection *cnc,
			      const gchar *id,
			      const gchar *comment,
			      GCancellable *cancellable,
			      GError **error)
{
	const gchar *ids[] = { id, NULL };
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	add_item_list (inner, ids);
	e_gw_xml_add_leaf (inner, "comment", comment);
	g_string_append (inner, "<retractingAllInstances>false</retractingAllInstances>"
		"<retractCausedByResend>false</retractCausedByResend>");
	e_gw_xml_add_leaf (inner, "retractType", "allMailboxes");

	return simple_call (cnc, "retract", inner, cancellable, error);
}

gboolean
e_gw_connection_retract_from_recipients_sync (EGwConnection *cnc,
					      const gchar * const *ids,
					      GCancellable *cancellable,
					      GError **error)
{
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (ids != NULL && ids[0] != NULL, FALSE);

	/* The POA takes a mail back only by its ID with the container
	 * (without, it answers success and does nothing) */
	add_item_list (inner, ids);
	e_gw_xml_add_leaf (inner, "retractType", "recipientMailboxes");

	return simple_call (cnc, "retract", inner, cancellable, error);
}

gboolean
e_gw_connection_complete_sync (EGwConnection *cnc,
			       const gchar *id,
			       gboolean completed,
			       GCancellable *cancellable,
			       GError **error)
{
	const gchar *ids[] = { id, NULL };
	GString *inner = g_string_new (NULL);

	g_return_val_if_fail (id != NULL, FALSE);

	add_item_list (inner, ids);

	return simple_call (cnc, completed ? "complete" : "uncomplete", inner, cancellable, error);
}

EGwResponse *
e_gw_connection_get_free_busy_sync (EGwConnection *cnc,
				    const gchar * const *emails,
				    const gchar *start_utc,
				    const gchar *end_utc,
				    guint wait_seconds,
				    GCancellable *cancellable,
				    GError **error)
{
	GString *inner = g_string_new ("<users>");
	EGwResponse *response, *result = NULL;
	gchar *session;
	gint64 deadline;
	guint ii;

	g_return_val_if_fail (emails != NULL, NULL);

	for (ii = 0; emails[ii]; ii++) {
		g_string_append (inner, "<user>");
		e_gw_xml_add_leaf (inner, "email", emails[ii]);
		g_string_append (inner, "</user>");
	}
	g_string_append (inner, "</users>");
	e_gw_xml_add_leaf (inner, "startDate", start_utc);
	e_gw_xml_add_leaf (inner, "endDate", end_utc);

	response = e_gw_connection_call_sync (cnc, "startFreeBusySession", inner->str, cancellable, error);
	g_string_free (inner, TRUE);
	if (!response)
		return NULL;
	session = e_gw_xml_dup_text (e_gw_response_get_node (response), "freeBusySessionId");
	e_gw_response_free (response);
	if (!session || !*session) {
		g_free (session);
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_XML, _("The server started no free/busy search"));
		return NULL;
	}

	/* The POA asks the other post offices: wait for their answers a while */
	inner = g_string_new (NULL);
	e_gw_xml_add_leaf (inner, "freeBusySessionId", session);
	deadline = g_get_monotonic_time () + (gint64) wait_seconds * G_USEC_PER_SEC;
	while (TRUE) {
		gint64 outstanding;

		e_gw_response_free (result);
		result = e_gw_connection_call_sync (cnc, "getFreeBusy", inner->str, cancellable, error);
		if (!result)
			break;
		outstanding = e_gw_xml_get_int (e_gw_response_get_node (result), "freeBusyStats/outstanding", -1);
		if (outstanding < 0)
			outstanding = e_gw_xml_get_int (e_gw_response_get_node (result), "freeBusyInfo/freeBusyStats/outstanding", 0);
		if (outstanding <= 0 || g_get_monotonic_time () >= deadline || g_cancellable_is_cancelled (cancellable))
			break;
		g_usleep (700 * 1000);
	}

	response = e_gw_connection_call_sync (cnc, "closeFreeBusySession", inner->str, NULL, NULL);
	e_gw_response_free (response);
	g_string_free (inner, TRUE);
	g_free (session);

	return result;
}
