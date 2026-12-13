/*
 * camel-groupwise-mime.c: MIME messages to GroupWise items for sending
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

#include <glib/gi18n-lib.h>

#include "e-gw-xml.h"

#include "camel-groupwise-mime.h"

typedef struct {
	gchar *name;
	gchar *content_type;
	gchar *charset;		/* of a text, NULL: none known */
	gchar *content_id;	/* with <>, as the POA keeps it */
	GBytes *data;
	gboolean hidden;
	gchar *xml;		/* a reference to a GroupWise item instead */
} Attachment;

typedef struct {
	gchar *text;		/* UTF-8 */
	gchar *html;		/* UTF-8 */
	GPtrArray *images;	/* Attachment, pictures of the HTML body */
	GPtrArray *attachments;	/* Attachment */
	CamelGroupwiseEmbedFunc embed_func;
	gpointer embed_data;
	gchar *link;		/* marks a forwarded item as forwarded */
	gboolean secured;	/* signed or encrypted (S/MIME, PGP) */
	gboolean encrypted;	/* no readable content */
	gboolean unreadable;	/* not for GroupWise clients either (PGP) */
} Parts;

static void
attachment_free (Attachment *attachment)
{
	g_free (attachment->name);
	g_free (attachment->content_type);
	g_free (attachment->charset);
	g_free (attachment->content_id);
	g_free (attachment->xml);
	g_bytes_unref (attachment->data);
	g_free (attachment);
}

/* The content without transfer encoding */
static GBytes *
decoded_bytes (CamelDataWrapper *content,
	       GCancellable *cancellable,
	       GError **error)
{
	GOutputStream *out = g_memory_output_stream_new_resizable ();
	GBytes *bytes = NULL;

	if (camel_data_wrapper_decode_to_output_stream_sync (content, out, cancellable, error) >= 0 &&
	    g_output_stream_close (out, cancellable, error))
		bytes = g_memory_output_stream_steal_as_bytes (G_MEMORY_OUTPUT_STREAM (out));
	g_object_unref (out);

	return bytes;
}

/* A message attached as it is (forwarded as attachment) */
static GBytes *
written_bytes (CamelDataWrapper *content,
	       GCancellable *cancellable,
	       GError **error)
{
	GOutputStream *out = g_memory_output_stream_new_resizable ();
	GBytes *bytes = NULL;

	if (camel_data_wrapper_write_to_output_stream_sync (content, out, cancellable, error) >= 0 &&
	    g_output_stream_close (out, cancellable, error))
		bytes = g_memory_output_stream_steal_as_bytes (G_MEMORY_OUTPUT_STREAM (out));
	g_object_unref (out);

	return bytes;
}

static gchar *
to_utf8 (GBytes *bytes,
	 CamelContentType *ct)
{
	const gchar *charset = camel_content_type_param (ct, "charset");
	gsize size;
	const gchar *data = g_bytes_get_data (bytes, &size);
	gchar *text;

	if (!charset || !g_ascii_strcasecmp (charset, "utf-8") || !g_ascii_strcasecmp (charset, "us-ascii")) {
		if (g_utf8_validate (data, size, NULL))
			return g_strndup (data, size);
		charset = "ISO-8859-1";
	}

	text = g_convert_with_fallback (data, size, "UTF-8", camel_iconv_charset_name (charset), "?", NULL, NULL, NULL);

	return text ? text : g_utf8_make_valid (data, size);
}

/* The HTML body declares UTF-8 itself, as the GroupWise client writes it:
 * the client shows the body by what it declares. A declaration of another
 * charset would contradict the UTF-8 text and goes. */
static gchar *
html_with_charset (const gchar *html)
{
	static const gchar *meta = "<meta http-equiv=\"Content-Type\" content=\"text/html; charset=utf-8\">";
	GRegex *other, *head, *root;
	gchar *cleaned, *result;

	other = g_regex_new ("<meta[^>]*charset[^>]*>", G_REGEX_CASELESS, 0, NULL);
	cleaned = g_regex_replace_literal (other, html, -1, 0, "", 0, NULL);
	g_regex_unref (other);
	if (!cleaned)
		cleaned = g_strdup (html);

	head = g_regex_new ("<head(\\s[^>]*)?>", G_REGEX_CASELESS, 0, NULL);
	root = g_regex_new ("<html(\\s[^>]*)?>", G_REGEX_CASELESS, 0, NULL);
	if (g_regex_match (head, cleaned, 0, NULL)) {
		gchar *replacement = g_strconcat ("\\0", meta, NULL);

		result = g_regex_replace (head, cleaned, -1, 0, replacement, G_REGEX_MATCH_DEFAULT, NULL);
		g_free (replacement);
	} else if (g_regex_match (root, cleaned, 0, NULL)) {
		gchar *replacement = g_strconcat ("\\0<head>", meta, "</head>", NULL);

		result = g_regex_replace (root, cleaned, -1, 0, replacement, G_REGEX_MATCH_DEFAULT, NULL);
		g_free (replacement);
	} else {
		result = g_strconcat (meta, cleaned, NULL);
	}
	g_regex_unref (head);
	g_regex_unref (root);

	if (!result)
		result = g_steal_pointer (&cleaned);
	g_free (cleaned);

	return result;
}

static gchar *
html_to_text (const gchar *html)
{
	CamelMimeFilter *filter = camel_mime_filter_html_new ();
	gchar *out = NULL, *text;
	gsize out_len = 0, prespace = 0;

	camel_mime_filter_complete (filter, (gchar *) html, strlen (html), 0, &out, &out_len, &prespace);
	text = g_strndup (out, out_len);
	g_object_unref (filter);

	return g_strstrip (text);
}

static gboolean
is_attachment (CamelMimePart *part)
{
	const gchar *disposition = camel_mime_part_get_disposition (part);

	return disposition && g_ascii_strcasecmp (disposition, "attachment") == 0;
}

static gboolean
collect_parts (CamelMimePart *part,
	       gboolean in_related,
	       Parts *parts,
	       GCancellable *cancellable,
	       GError **error)
{
	CamelDataWrapper *content = camel_medium_get_content (CAMEL_MEDIUM (part));
	CamelContentType *ct = camel_mime_part_get_content_type (part);
	Attachment *attachment;
	GBytes *bytes;
	gchar *type;

	if (!content)
		return TRUE;

	/* Signed or encrypted (S/MIME, PGP/MIME): the message goes to the
	 * recipients as it is, as the hidden Mime.822 (see
	 * camel_groupwise_item_from_message_full()); the item gets what can be
	 * read for GroupWise clients: the signed content, nothing of an
	 * encrypted one */
	if (camel_content_type_is (ct, "multipart", "signed")) {
		CamelMimePart *signature;

		parts->secured = TRUE;
		if (!CAMEL_IS_MULTIPART (content) ||
		    camel_multipart_get_number (CAMEL_MULTIPART (content)) <= CAMEL_MULTIPART_SIGNED_SIGNATURE)
			return TRUE;
		if (!collect_parts (camel_multipart_get_part (CAMEL_MULTIPART (content), CAMEL_MULTIPART_SIGNED_CONTENT),
				    in_related, parts, cancellable, error))
			return FALSE;

		/* An S/MIME signature as the GroupWise client keeps it: the
		 * hidden smime.p7s, by which the client knows the message as
		 * signed (a visible one made it crash) */
		signature = camel_multipart_get_part (CAMEL_MULTIPART (content), CAMEL_MULTIPART_SIGNED_SIGNATURE);
		ct = camel_mime_part_get_content_type (signature);
		if (camel_content_type_is (ct, "application", "pkcs7-signature") ||
		    camel_content_type_is (ct, "application", "x-pkcs7-signature")) {
			bytes = decoded_bytes (camel_medium_get_content (CAMEL_MEDIUM (signature)), cancellable, error);
			if (!bytes)
				return FALSE;
			attachment = g_new0 (Attachment, 1);
			attachment->data = bytes;
			attachment->content_type = g_strdup ("application/pkcs7-signature");
			attachment->name = g_strdup ("smime.p7s");
			attachment->hidden = TRUE;
			g_ptr_array_add (parts->attachments, attachment);
		}
		return TRUE;
	}
	/* S/MIME encrypted: as the GroupWise client keeps it, the smime.p7m as
	 * an attachment as well; by it the client knows the message and
	 * decrypts it (the smimeType of the item cannot be set over SOAP) */
	if (camel_content_type_is (ct, "application", "pkcs7-mime") || camel_content_type_is (ct, "application", "x-pkcs7-mime")) {
		parts->secured = TRUE;
		parts->encrypted = TRUE;
		bytes = decoded_bytes (content, cancellable, error);
		if (!bytes)
			return FALSE;
		attachment = g_new0 (Attachment, 1);
		attachment->data = bytes;
		attachment->content_type = g_strdup ("application/x-pkcs7-mime");
		attachment->name = g_strdup ("smime.p7m");
		g_ptr_array_add (parts->attachments, attachment);
		return TRUE;
	}
	/* PGP/MIME encrypted: nothing a GroupWise client can read */
	if (camel_content_type_is (ct, "multipart", "encrypted")) {
		parts->secured = TRUE;
		parts->encrypted = TRUE;
		parts->unreadable = TRUE;
		return TRUE;
	}

	if (CAMEL_IS_MULTIPART (content)) {
		CamelMultipart *multipart = CAMEL_MULTIPART (content);
		gboolean related = camel_content_type_is (ct, "multipart", "related");
		guint ii;

		for (ii = 0; ii < camel_multipart_get_number (multipart); ii++) {
			if (!collect_parts (camel_multipart_get_part (multipart, ii), related, parts, cancellable, error))
				return FALSE;
		}
		return TRUE;
	}

	if (!is_attachment (part) && !CAMEL_IS_MIME_MESSAGE (content)) {
		if (camel_content_type_is (ct, "text", "plain") && !parts->text) {
			bytes = decoded_bytes (content, cancellable, error);
			if (!bytes)
				return FALSE;
			parts->text = to_utf8 (bytes, ct);
			g_bytes_unref (bytes);
			return TRUE;
		}
		if (camel_content_type_is (ct, "text", "html") && !parts->html) {
			bytes = decoded_bytes (content, cancellable, error);
			if (!bytes)
				return FALSE;
			parts->html = to_utf8 (bytes, ct);
			g_bytes_unref (bytes);
			return TRUE;
		}
	}

	/* A GroupWise message forwarded as attachment: the item itself, as the
	 * GroupWise client forwards it */
	if (CAMEL_IS_MIME_MESSAGE (content) && parts->embed_func &&
	    camel_medium_get_header (CAMEL_MEDIUM (content), CAMEL_GROUPWISE_ITEM_ID_HEADER)) {
		gchar *link = NULL;
		gchar *reference = parts->embed_func (camel_medium_get_header (CAMEL_MEDIUM (content), CAMEL_GROUPWISE_ITEM_ID_HEADER),
			&link, parts->embed_data, cancellable);

		if (reference) {
			const gchar *subject = camel_mime_message_get_subject (CAMEL_MIME_MESSAGE (content));
			gchar *name_start = strstr (reference, "<name>"), *name_end = strstr (reference, "</name>");

			/* Named after the message, as the GroupWise client does ("FILE" otherwise) */
			if (subject && *subject && name_start && name_end && name_end > name_start) {
				GString *named = g_string_new_len (reference, name_start - reference);

				e_gw_xml_add_leaf (named, "name", subject);
				g_string_append (named, name_end + strlen ("</name>"));
				g_free (reference);
				reference = g_string_free (named, FALSE);
			}

			attachment = g_new0 (Attachment, 1);
			attachment->xml = reference;
			g_ptr_array_add (parts->attachments, attachment);
			if (!parts->link)
				parts->link = link, link = NULL;
			g_free (link);
			return TRUE;
		}
		g_free (link);
	}

	bytes = CAMEL_IS_MIME_MESSAGE (content) ? written_bytes (content, cancellable, error) :
		decoded_bytes (content, cancellable, error);
	if (!bytes)
		return FALSE;

	type = camel_content_type_simple (ct);
	attachment = g_new0 (Attachment, 1);
	attachment->data = bytes;
	attachment->content_type = type;
	if (camel_content_type_is (ct, "text", "*") && camel_content_type_param (ct, "charset"))
		attachment->charset = g_strdup (camel_iconv_charset_name (camel_content_type_param (ct, "charset")));
	attachment->name = g_strdup (camel_mime_part_get_filename (part));
	if (!attachment->name)
		attachment->name = g_strdup (CAMEL_IS_MIME_MESSAGE (content) ?
			(camel_mime_message_get_subject (CAMEL_MIME_MESSAGE (content)) ?
			 camel_mime_message_get_subject (CAMEL_MIME_MESSAGE (content)) : "message.eml") :
			"attachment");

	/* A picture the HTML body refers to */
	if (in_related && camel_mime_part_get_content_id (part) && !is_attachment (part)) {
		attachment->content_id = g_strdup_printf ("<%s>", camel_mime_part_get_content_id (part));
		attachment->hidden = TRUE;
		g_ptr_array_add (parts->images, attachment);
	} else {
		g_ptr_array_add (parts->attachments, attachment);
	}

	return TRUE;
}

static void
add_attachment_xml (GString *xml,
		    Attachment *attachment)
{
	gsize size;
	const guchar *data;
	gchar *encoded;

	if (attachment->xml) {
		g_string_append (xml, attachment->xml);
		return;
	}

	data = g_bytes_get_data (attachment->data, &size);
	encoded = g_base64_encode (data, size);

	g_string_append (xml, "<attachment>");
	e_gw_xml_add_leaf (xml, "name", attachment->name);
	/* Without it the POA takes a text for US-ASCII */
	if (attachment->charset)
		e_gw_xml_add_leaf (xml, "charset", attachment->charset);
	if (attachment->content_type)
		e_gw_xml_add_leaf (xml, "contentType", attachment->content_type);
	if (attachment->content_id)
		e_gw_xml_add_leaf (xml, "contentId", attachment->content_id);
	e_gw_xml_add_int (xml, "size", size);
	if (attachment->hidden)
		g_string_append (xml, "<hidden>1</hidden>");
	g_string_append_printf (xml, "<data>%s</data></attachment>", encoded);

	g_free (encoded);
}

/* Inline PGP: the armor must reach the recipients unchanged as well */
static gboolean
has_pgp_armor (const gchar *text)
{
	return text && (strstr (text, "-----BEGIN PGP SIGNED MESSAGE-----") || strstr (text, "-----BEGIN PGP MESSAGE-----"));
}

static gboolean
is_private_header (const gchar *line)
{
	return g_ascii_strncasecmp (line, "Bcc:", 4) == 0 ||
		g_ascii_strncasecmp (line, "X-GroupWise-", 12) == 0 ||
		g_ascii_strncasecmp (line, "X-Evolution-", 12) == 0;
}

/* Lines end in CRLF throughout, as in the Mime.822 of the GroupWise
 * client: Camel ends the header block with a bare LF, and the client
 * cannot read the signature of such a message. Signatures are computed on
 * CRLF lines, so they stay valid. Frees @text. */
static GBytes *
crlf_bytes (GString *text)
{
	GString *out = g_string_sized_new (text->len + text->len / 32);
	gsize ii;

	for (ii = 0; ii < text->len; ii++) {
		if (text->str[ii] == '\n' && (ii == 0 || text->str[ii - 1] != '\r'))
			g_string_append_c (out, '\r');
		g_string_append_c (out, text->str[ii]);
	}
	g_string_free (text, TRUE);

	return g_string_free_to_bytes (out);
}

/* The message as the recipients get it (the hidden Mime.822 the GWIA sends
 * on as it is): without Bcc and the headers for this provider and for
 * Evolution. Only the header lines go, the body stays byte for byte, so a
 * signature stays valid (it does not cover the headers of the message). */
static GBytes *
original_mime (CamelMimeMessage *message,
	       GCancellable *cancellable,
	       GError **error)
{
	GBytes *bytes = written_bytes (CAMEL_DATA_WRAPPER (message), cancellable, error);
	GString *out;
	gsize size, pos = 0;
	const gchar *data;
	gboolean skipping = FALSE;

	if (!bytes)
		return NULL;

	data = g_bytes_get_data (bytes, &size);
	out = g_string_sized_new (size);
	while (pos < size) {
		const gchar *eol = memchr (data + pos, '\n', size - pos);
		gsize len = eol ? (gsize) (eol - (data + pos)) + 1 : size - pos;
		const gchar *line = data + pos;

		/* The empty line: the body follows */
		if (line[0] == '\n' || (line[0] == '\r' && len > 1 && line[1] == '\n')) {
			g_string_append_len (out, line, size - pos);
			break;
		}
		/* A folded line belongs to the header before */
		if (line[0] != ' ' && line[0] != '\t')
			skipping = is_private_header (line);
		if (!skipping)
			g_string_append_len (out, line, len);
		pos += len;
	}
	g_bytes_unref (bytes);

	return crlf_bytes (out);
}

static void
add_recipient (GString *xml,
	       const gchar *name,
	       const gchar *email,
	       const gchar *dist_type)
{
	g_string_append (xml, "<recipient>");
	if (name && *name)
		e_gw_xml_add_leaf (xml, "displayName", name);
	e_gw_xml_add_leaf (xml, "email", email);
	e_gw_xml_add_leaf (xml, "distType", dist_type);
	g_string_append (xml, "</recipient>");
}

static gboolean
address_in (CamelInternetAddress *list,
	    const gchar *email)
{
	return list && camel_internet_address_find_address (list, email, NULL) >= 0;
}

/* TO and CC as the headers say, everything else of the envelope is BC */
static guint
add_recipients (GString *xml,
		CamelMimeMessage *message,
		CamelAddress *envelope)
{
	CamelInternetAddress *to = camel_mime_message_get_recipients (message, CAMEL_RECIPIENT_TYPE_TO);
	CamelInternetAddress *cc = camel_mime_message_get_recipients (message, CAMEL_RECIPIENT_TYPE_CC);
	CamelInternetAddress *bcc = camel_mime_message_get_recipients (message, CAMEL_RECIPIENT_TYPE_BCC);
	const gchar *name, *email;
	guint count = 0;
	gint ii;

	if (envelope && CAMEL_IS_INTERNET_ADDRESS (envelope)) {
		for (ii = 0; camel_internet_address_get (CAMEL_INTERNET_ADDRESS (envelope), ii, &name, &email); ii++, count++)
			add_recipient (xml, name, email, address_in (to, email) ? "TO" : address_in (cc, email) ? "CC" : "BC");
		return count;
	}

	for (ii = 0; to && camel_internet_address_get (to, ii, &name, &email); ii++, count++)
		add_recipient (xml, name, email, "TO");
	for (ii = 0; cc && camel_internet_address_get (cc, ii, &name, &email); ii++, count++)
		add_recipient (xml, name, email, "CC");
	for (ii = 0; bcc && camel_internet_address_get (bcc, ii, &name, &email); ii++, count++)
		add_recipient (xml, name, email, "BC");

	return count;
}

/* The GroupWise send options the composer put on the message (see
 * e-groupwise-send-options.c): "key=value" pairs separated by ';' */
#define SEND_OPTIONS_HEADER "X-GroupWise-Send-Options"

typedef struct {
	gboolean private;
	gchar *security;	/* ItemSecurity, NULL for Normal */
	gboolean reply_convenient;
	gint reply_days;	/* > 0: a reply within that many days */
	gint expire_days;	/* > 0: the item expires after that many days */
	gchar *delay;		/* ISO 8601 time to deliver at */
	gboolean conceal;
	gboolean notify_deleted;
} SendOptions;

static const gchar *securities[] = {
	"Proprietary", "Confidential", "Secret", "TopSecret", "ForYourEyesOnly", NULL
};

static void
send_options_parse (CamelMimeMessage *message,
		    SendOptions *options)
{
	const gchar *header = camel_medium_get_header (CAMEL_MEDIUM (message), SEND_OPTIONS_HEADER);
	gchar **pairs;
	guint ii;

	memset (options, 0, sizeof (*options));
	if (!header)
		return;

	pairs = g_strsplit (header, ";", -1);
	for (ii = 0; pairs[ii]; ii++) {
		gchar *key = g_strstrip (pairs[ii]), *value = strchr (key, '=');

		if (!value)
			continue;
		*value++ = '\0';
		g_strstrip (key);
		g_strstrip (value);

		if (g_str_equal (key, "private"))
			options->private = atoi (value) != 0;
		else if (g_str_equal (key, "security") && g_strv_contains (securities, value))
			options->security = g_strdup (value);
		else if (g_str_equal (key, "reply")) {
			if (g_str_equal (value, "convenient"))
				options->reply_convenient = TRUE;
			else
				options->reply_days = CLAMP (atoi (value), 0, 999);
		} else if (g_str_equal (key, "expire-days"))
			options->expire_days = CLAMP (atoi (value), 0, 9999);
		else if (g_str_equal (key, "delay")) {
			GDateTime *dt = g_date_time_new_from_iso8601 (value, NULL);

			if (dt) {
				options->delay = g_date_time_format (dt, "%Y-%m-%dT%H:%M:%SZ");
				g_date_time_unref (dt);
			}
		} else if (g_str_equal (key, "conceal"))
			options->conceal = atoi (value) != 0;
		else if (g_str_equal (key, "notify-deleted"))
			options->notify_deleted = atoi (value) != 0;
	}
	g_strfreev (pairs);
}

/* The labels (tags) the composer's GroupWise send options chose for the
 * message, as categories to give it: "labels=" with the tags URI-escaped,
 * separated by ','. An empty array without. */
gchar **
camel_groupwise_send_options_dup_labels (CamelMimeMessage *message)
{
	const gchar *header = camel_medium_get_header (CAMEL_MEDIUM (message), SEND_OPTIONS_HEADER);
	GPtrArray *tags = g_ptr_array_new ();
	gchar **pairs;
	guint ii;

	pairs = header ? g_strsplit (header, ";", -1) : NULL;
	for (ii = 0; pairs && pairs[ii]; ii++) {
		gchar *pair = g_strstrip (pairs[ii]);

		if (g_str_has_prefix (pair, "labels=")) {
			gchar **escaped = g_strsplit (pair + 7, ",", -1);
			guint jj;

			for (jj = 0; escaped[jj]; jj++) {
				gchar *tag = g_uri_unescape_string (g_strstrip (escaped[jj]), NULL);

				if (tag && *tag)
					g_ptr_array_add (tags, tag);
				else
					g_free (tag);
			}
			g_strfreev (escaped);
		}
	}
	g_strfreev (pairs);
	g_ptr_array_add (tags, NULL);

	return (gchar **) g_ptr_array_free (tags, FALSE);
}

/* Now plus @days, as the POA wants it */
static gchar *
utc_in_days (gint days)
{
	GDateTime *now = g_date_time_new_now_utc (), *then = g_date_time_add_days (now, days);
	gchar *str = g_date_time_format (then, "%Y-%m-%dT%H:%M:%SZ");

	g_date_time_unref (then);
	g_date_time_unref (now);

	return str;
}

/* X-Priority 1-2 / Importance: high are high, 4-5 / low are low */
static const gchar *
priority_of (CamelMimeMessage *message)
{
	const gchar *x_priority = camel_medium_get_header (CAMEL_MEDIUM (message), "X-Priority");
	const gchar *importance = camel_medium_get_header (CAMEL_MEDIUM (message), "Importance");
	gint level = x_priority ? atoi (x_priority) : 3;

	while (importance && g_ascii_isspace (*importance))
		importance++;
	if (importance && g_ascii_strncasecmp (importance, "high", 4) == 0)
		level = 1;
	else if (importance && g_ascii_strncasecmp (importance, "low", 3) == 0)
		level = 5;

	return level == 1 || level == 2 ? "High" : level == 4 || level == 5 ? "Low" : NULL;
}

gchar *
camel_groupwise_item_from_message (CamelMimeMessage *message,
				   CamelAddress *recipients,
				   gboolean draft,
				   const gchar *link_xml,
				   CamelGroupwiseEmbedFunc embed_func,
				   gpointer embed_data,
				   GCancellable *cancellable,
				   GError **error)
{
	return camel_groupwise_item_from_message_full (message, recipients, draft, link_xml, NULL,
		embed_func, embed_data, cancellable, error);
}

/* As camel_groupwise_item_from_message(), the item with the categories
 * @category_ids as well */
gchar *
camel_groupwise_item_from_message_full (CamelMimeMessage *message,
					CamelAddress *recipients,
					gboolean draft,
					const gchar *link_xml,
					const gchar * const *category_ids,
					CamelGroupwiseEmbedFunc embed_func,
					gpointer embed_data,
					GCancellable *cancellable,
					GError **error)
{
	Parts parts = { NULL, NULL, NULL, NULL, embed_func, embed_data, NULL, FALSE, FALSE, FALSE };
	GBytes *original = NULL;
	GString *xml;
	const gchar *priority;
	SendOptions options;
	gboolean read_receipt;
	gchar *text;
	guint ii, count;

	g_return_val_if_fail (CAMEL_IS_MIME_MESSAGE (message), NULL);

	parts.images = g_ptr_array_new_with_free_func ((GDestroyNotify) attachment_free);
	parts.attachments = g_ptr_array_new_with_free_func ((GDestroyNotify) attachment_free);

	if (!collect_parts (CAMEL_MIME_PART (message), FALSE, &parts, cancellable, error)) {
		g_ptr_array_unref (parts.images);
		g_ptr_array_unref (parts.attachments);
		g_free (parts.text);
		g_free (parts.html);
		g_free (parts.link);
		return NULL;
	}

	xml = g_string_new ("<item xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" xsi:type=\"Mail\">");
	if (draft)
		e_gw_xml_add_leaf (xml, "source", "draft");
	e_gw_xml_add_leaf (xml, "subject", camel_mime_message_get_subject (message));
	if (category_ids && *category_ids) {
		g_string_append (xml, "<categories>");
		for (ii = 0; category_ids[ii]; ii++)
			e_gw_xml_add_leaf (xml, "category", category_ids[ii]);
		g_string_append (xml, "</categories>");
	}

	g_string_append (xml, "<distribution><recipients>");
	count = add_recipients (xml, message, recipients);
	g_string_append (xml, "</recipients>");
	/* "Request Read Receipt" of the composer: GroupWise sends the sender
	 * a mail when a recipient opens the message (its return notification;
	 * for recipients on the Internet it asks as the header does) */
	read_receipt = !draft && camel_medium_get_header (CAMEL_MEDIUM (message), "Disposition-Notification-To");
	/* The GroupWise send options of the composer; a draft keeps none */
	if (draft)
		memset (&options, 0, sizeof (options));
	else
		send_options_parse (message, &options);
	if (read_receipt || options.notify_deleted || options.reply_convenient || options.reply_days > 0) {
		g_string_append (xml, "<sendoptions>");
		if (options.reply_convenient)
			g_string_append (xml, "<requestReply><whenConvenient>1</whenConvenient></requestReply>");
		else if (options.reply_days > 0) {
			gchar *by = utc_in_days (options.reply_days);

			g_string_append_printf (xml, "<requestReply><byDate>%s</byDate></requestReply>", by);
			g_free (by);
		}
		if (read_receipt || options.notify_deleted) {
			g_string_append (xml, "<notification>");
			if (read_receipt)
				g_string_append (xml, "<opened><mail>1</mail></opened>");
			if (options.notify_deleted)
				g_string_append (xml, "<deleted><mail>1</mail></deleted>");
			g_string_append (xml, "</notification>");
		}
		g_string_append (xml, "</sendoptions>");
	}
	g_string_append (xml, "</distribution>");

	if (!count && !draft) {
		g_set_error_literal (error, CAMEL_SERVICE_ERROR, CAMEL_SERVICE_ERROR_INVALID,
			_("The message has no recipients"));
		g_string_free (xml, TRUE);
		g_free (options.security);
		g_free (options.delay);
		g_ptr_array_unref (parts.images);
		g_ptr_array_unref (parts.attachments);
		g_free (parts.text);
		g_free (parts.html);
		g_free (parts.link);
		return NULL;
	}

	/* Private: proxies do not see it; the classification is a label only */
	if (options.private)
		g_string_append (xml, "<class>Private</class>");
	if (options.security)
		e_gw_xml_add_leaf (xml, "security", options.security);

	priority = priority_of (message);
	if (priority || options.expire_days > 0 || options.delay || options.conceal) {
		g_string_append (xml, "<options>");
		if (priority)
			g_string_append_printf (xml, "<priority>%s</priority>", priority);
		if (options.expire_days > 0) {
			gchar *expires = utc_in_days (options.expire_days);

			g_string_append_printf (xml, "<expires>%s</expires>", expires);
			g_free (expires);
		}
		if (options.delay)
			g_string_append_printf (xml, "<delayDeliveryUntil>%s</delayDeliveryUntil>", options.delay);
		if (options.conceal)
			g_string_append (xml, "<concealSubject>1</concealSubject>");
		g_string_append (xml, "</options>");
	}
	g_free (options.security);
	g_free (options.delay);

	if (has_pgp_armor (parts.text))
		parts.secured = TRUE;
	if (parts.secured) {
		original = original_mime (message, cancellable, error);
		if (!original) {
			g_string_free (xml, TRUE);
			g_ptr_array_unref (parts.images);
			g_ptr_array_unref (parts.attachments);
			g_free (parts.text);
			g_free (parts.html);
			g_free (parts.link);
			return NULL;
		}
	}

	/* The text part; for an HTML-only message its text; for a PGP
	 * encrypted one a word for GroupWise clients, which cannot open it */
	text = parts.text ? g_strdup (parts.text) : parts.html ? html_to_text (parts.html) :
		parts.unreadable ? g_strdup (_("This message is encrypted. Open it in an e-mail program that can decrypt it.")) : NULL;
	if (text && *text) {
		gchar *encoded = g_base64_encode ((const guchar *) text, strlen (text));

		g_string_append_printf (xml, "<message><part length=\"%" G_GSIZE_FORMAT "\" contentType=\"text/plain\">%s</part></message>",
			strlen (text), encoded);
		g_free (encoded);
	}
	g_free (text);

	if (parts.html || parts.images->len || parts.attachments->len || original) {
		g_string_append (xml, "<attachments>");
		if (parts.html) {
			gchar *html = html_with_charset (parts.html);
			Attachment body = { (gchar *) "Text.htm", (gchar *) "TEXT/HTML", (gchar *) "UTF-8", NULL,
				g_bytes_new_static (html, strlen (html)), TRUE };

			add_attachment_xml (xml, &body);
			g_bytes_unref (body.data);
			g_free (html);
		}
		for (ii = 0; ii < parts.images->len; ii++)
			add_attachment_xml (xml, parts.images->pdata[ii]);
		for (ii = 0; ii < parts.attachments->len; ii++)
			add_attachment_xml (xml, parts.attachments->pdata[ii]);
		/* As the POA keeps the original of a message from the Internet:
		 * the GWIA sends this one instead of building the MIME itself */
		if (original) {
			Attachment mime = { (gchar *) "Mime.822", (gchar *) "Message/RFC822", NULL, NULL, original, TRUE };

			add_attachment_xml (xml, &mime);
		}
		g_string_append (xml, "</attachments>");
	}
	/* One link: a reply's before that of a message forwarded in it */
	if (link_xml)
		g_string_append (xml, link_xml);
	else if (parts.link)
		g_string_append (xml, parts.link);
	/* No <smimeType>: the POA drops it, sent and with modifyItem */
	if (original)
		g_bytes_unref (original);

	g_string_append (xml, "</item>");

	g_ptr_array_unref (parts.images);
	g_ptr_array_unref (parts.attachments);
	g_free (parts.text);
	g_free (parts.html);
	g_free (parts.link);

	return g_string_free (xml, FALSE);
}
