/*
 * e-groupwise-filr.c: large attachments as links to files in OpenText Filr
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

/*
 * When a GroupWise account sends a message with attachments larger than the
 * limit of the account (GroupWise Settings > Filr), the composer offers to
 * put them into Filr: they are uploaded, links that expire take their place
 * in the text, and the message goes out with the links. Options > Attachments
 * as Filr Links… does the same at any time and for smaller ones.
 *
 * On sending this runs in the "presend" signal, like Evolution's own
 * questions. Evolution has read the text for the message by then, so it is
 * read again with the links. If anything fails, the files are deleted in
 * Filr, the attachments stay where they are and nothing is sent.
 *
 * Signed or encrypted messages are never asked about: the files in Filr are
 * neither. The menu item does it for them too, and says so.
 */

#include <string.h>

#include <glib/gi18n-lib.h>
#include <libedataserverui/libedataserverui.h>
#include <glib/gstdio.h>

#include <e-util/e-util.h>
#include <composer/e-msg-composer.h>
#include <composer/e-composer-header-table.h>
#include <shell/e-shell.h>

#include "camel-groupwise-settings.h"
#include "e-gw-backend-utils.h"
#include "e-gw-filr.h"

#include "e-groupwise-filr.h"
#include "e-groupwise-ui-utils.h"

#define FILR_ACTION "groupwise-filr"
#define FILR_ATTACHMENT_ACTION "groupwise-filr-attachment"
#define MEGABYTE (1024 * 1024)

typedef struct {
	EExtension parent;
} EGroupwiseFilr;

typedef struct {
	EExtensionClass parent_class;
} EGroupwiseFilrClass;

GType e_groupwise_filr_get_type (void);

G_DEFINE_DYNAMIC_TYPE (EGroupwiseFilr, e_groupwise_filr, E_TYPE_EXTENSION)

/* An attachment that can go to Filr */
typedef struct {
	EAttachment *attachment;
	CamelMimePart *part;
	gchar *name;
	guint64 size;
	gboolean chosen;
	EGwFilrFile *file;	/* once uploaded */
} Item;

/* ------------------------------------------------------------------ */
/* The password */

static gchar *
password_uid (const gchar *url,
	      const gchar *user)
{
	return g_strdup_printf ("evolution-groupwise-filr:%s@%s", user, url);
}

gchar *
e_groupwise_filr_lookup_password_sync (const gchar *url,
				       const gchar *user,
				       ESourceRegistry *registry,
				       ESource *account_source,
				       GCancellable *cancellable)
{
	gchar *uid = password_uid (url, user), *password = NULL;
	GError *error = NULL;

	if (!e_secret_store_lookup_sync (uid, &password, cancellable, &error)) {
		g_debug ("filr: no password: %s", error ? error->message : "?");
		g_clear_error (&error);
	}
	g_free (uid);
	if (password && !*password)
		g_clear_pointer (&password, e_util_safe_free_string);

	/* The one of the GroupWise account, for the same user */
	if (!password && registry && account_source && user) {
		CamelGroupwiseSettings *settings = e_gw_backend_ref_settings (registry, account_source);
		gchar *gw_user = settings ? camel_network_settings_dup_user (CAMEL_NETWORK_SETTINGS (settings)) : NULL;

		if (gw_user && g_ascii_strcasecmp (gw_user, user) == 0)
			password = e_groupwise_ui_lookup_password_sync (registry, account_source, cancellable);
		g_free (gw_user);
		g_clear_object (&settings);
	}

	return password;
}

/* Each setting named, for the administrator who has to change it */
const gchar *
e_groupwise_filr_policy_problem (const EGwFilrInfo *info)
{
	if (!info->enabled)
		return _("The Filr server does not accept attachments from mail programs. Its administrator "
			 "can switch them on in the Office and mail settings.");
	if (!info->anonymous)
		return _("The Filr server does not allow links that open without logging in, as the recipients of "
			 "a message need them. Its administrator can allow them in the Office and mail settings.");
	if (!info->folder_id)
		return _("The Filr server has no folder for mail attachments for this user.");

	return NULL;
}

gboolean
e_groupwise_filr_store_password_sync (const gchar *url,
				      const gchar *user,
				      const gchar *password,
				      gboolean permanently,
				      GCancellable *cancellable,
				      GError **error)
{
	gchar *uid = password_uid (url, user);
	gchar *label = g_strdup_printf ("Filr: %s (%s)", user, url);
	gboolean success = e_secret_store_store_sync (uid, password, label, permanently, cancellable, error);

	g_free (label);
	g_free (uid);

	return success;
}

/* ------------------------------------------------------------------ */
/* What there is to do */

static EMsgComposer *
get_composer (EGroupwiseFilr *extension)
{
	return E_MSG_COMPOSER (e_extension_get_extensible (E_EXTENSION (extension)));
}

/* The identity (mail account) that sends; NULL: none chosen */
static ESource *
ref_identity (EMsgComposer *composer)
{
	ESourceRegistry *registry = e_shell_get_registry (e_msg_composer_get_shell (composer));
	gchar *identity_uid;
	ESource *identity;

	identity_uid = e_composer_header_table_dup_identity_uid (e_msg_composer_get_header_table (composer), NULL, NULL);
	identity = identity_uid ? e_source_registry_ref_source (registry, identity_uid) : NULL;
	g_free (identity_uid);

	return identity;
}

/* The settings of the GroupWise account that sends, when Filr is set up
 * there; NULL otherwise */
static CamelGroupwiseSettings *
ref_filr_settings (EMsgComposer *composer)
{
	ESourceRegistry *registry = e_shell_get_registry (e_msg_composer_get_shell (composer));
	CamelGroupwiseSettings *settings = NULL;
	ESource *identity = ref_identity (composer);
	gchar *url;

	if (identity) {
		settings = e_gw_backend_ref_settings (registry, identity);
		g_object_unref (identity);
	}

	url = settings ? camel_groupwise_settings_dup_filr_url (settings) : NULL;
	if (!url)
		g_clear_object (&settings);
	g_free (url);

	return settings;
}

/* The user name in Filr, by default the one of the GroupWise account */
static gchar *
dup_filr_user (CamelGroupwiseSettings *settings)
{
	gchar *user = camel_groupwise_settings_dup_filr_user (settings);

	return user ? user : camel_network_settings_dup_user (CAMEL_NETWORK_SETTINGS (settings));
}

static void
item_free (gpointer ptr)
{
	Item *item = ptr;

	g_object_unref (item->attachment);
	g_object_unref (item->part);
	g_free (item->name);
	e_gw_filr_file_free (item->file);
	g_free (item);
}

static GPtrArray *
collect_items (EMsgComposer *composer)
{
	GPtrArray *items = g_ptr_array_new_with_free_func (item_free);
	EAttachmentStore *store = e_attachment_view_get_store (e_msg_composer_get_attachment_view (composer));
	GList *attachments = e_attachment_store_get_attachments (store), *link;

	for (link = attachments; link; link = g_list_next (link)) {
		EAttachment *attachment = link->data;
		CamelMimePart *part = e_attachment_get_loading (attachment) ? NULL : e_attachment_ref_mime_part (attachment);
		CamelDataWrapper *content = part ? camel_medium_get_content (CAMEL_MEDIUM (part)) : NULL;
		GFileInfo *info;
		const gchar *name;
		Item *item;

		if (!content) {
			g_clear_object (&part);
			continue;
		}

		item = g_new0 (Item, 1);
		item->attachment = g_object_ref (attachment);
		item->part = part;

		info = e_attachment_ref_file_info (attachment);
		name = info ? g_file_info_get_display_name (info) : NULL;
		if (!name || !*name)
			name = camel_mime_part_get_filename (part);
		if (!name || !*name)
			name = _("Attachment");
		/* A forwarded message has its subject as the name */
		item->name = CAMEL_IS_MIME_MESSAGE (content) && !g_str_has_suffix (name, ".eml") ?
			g_strconcat (name, ".eml", NULL) : g_strdup (name);
		if (info && g_file_info_has_attribute (info, G_FILE_ATTRIBUTE_STANDARD_SIZE))
			item->size = g_file_info_get_size (info);
		if (!item->size)
			item->size = camel_data_wrapper_calculate_decoded_size_sync (content, NULL, NULL);
		g_clear_object (&info);

		g_ptr_array_add (items, item);
	}
	g_list_free_full (attachments, g_object_unref);

	return items;
}

static gboolean
action_is_active (EMsgComposer *composer,
		  const gchar *name)
{
	EUIManager *ui_manager = e_html_editor_get_ui_manager (e_msg_composer_get_editor (composer));
	EUIAction *action = e_ui_manager_get_action (ui_manager, name);

	return action && e_ui_action_get_active (action);
}

static gboolean
is_signed_or_encrypted (EMsgComposer *composer)
{
	return action_is_active (composer, "pgp-sign") || action_is_active (composer, "pgp-encrypt") ||
		action_is_active (composer, "smime-sign") || action_is_active (composer, "smime-encrypt");
}

static void
show_error (EMsgComposer *composer,
	    const gchar *primary,
	    const gchar *secondary)
{
	GtkWidget *dialog = gtk_message_dialog_new (GTK_WINDOW (composer), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", primary);

	gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (dialog), "%s", secondary);
	gtk_dialog_run (GTK_DIALOG (dialog));
	gtk_widget_destroy (dialog);
}

/* ------------------------------------------------------------------ */
/* The question which attachments go to Filr */

static void
choice_toggled_cb (GtkToggleButton *button,
		   GtkDialog *dialog)
{
	GPtrArray *checks = g_object_get_data (G_OBJECT (dialog), "checks");
	gboolean any = FALSE;
	guint ii;

	for (ii = 0; ii < checks->len; ii++)
		any = any || gtk_toggle_button_get_active (checks->pdata[ii]);
	gtk_dialog_set_response_sensitive (dialog, GTK_RESPONSE_ACCEPT, any);
}

/* Asks, with the items preselected that are chosen. GTK_RESPONSE_ACCEPT:
 * links for the chosen ones, _REJECT: send as it is, else cancelled. */
static gint
ask_items (EMsgComposer *composer,
	   GPtrArray *items,
	   const gchar *url,
	   guint limit_mb,
	   gboolean sending)
{
	GtkWidget *dialog, *box, *list, *label, *scrolled;
	GPtrArray *checks = g_ptr_array_new ();
	gchar *text, *markup;
	gint response;
	guint ii;

	dialog = gtk_dialog_new_with_buttons (_("Attachments as Filr Links"), GTK_WINDOW (composer),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL, NULL);
	if (sending)
		gtk_dialog_add_button (GTK_DIALOG (dialog), _("Send as _Attachments"), GTK_RESPONSE_REJECT);
	gtk_dialog_add_button (GTK_DIALOG (dialog), sending ? _("_Upload and Send Links") : _("_Upload and Insert Links"),
		GTK_RESPONSE_ACCEPT);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_ACCEPT);

	box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
	gtk_container_set_border_width (GTK_CONTAINER (box), 12);
	gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (dialog))), box, TRUE, TRUE, 0);

	if (sending)
		text = g_strdup_printf (_("The attachments are larger than %u MB. Send links to the files instead?"), limit_mb);
	else
		text = g_strdup (_("Send links to the files instead of these attachments?"));
	markup = g_markup_printf_escaped ("<b>%s</b>", text);
	label = gtk_label_new (NULL);
	gtk_label_set_markup (GTK_LABEL (label), markup);
	gtk_label_set_xalign (GTK_LABEL (label), 0);
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 60);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);
	g_free (markup);
	g_free (text);

	text = g_strdup_printf (_("The files are uploaded to %s. Everybody who has the link can download them, without "
		"a login, until it expires."), strstr (url, "://") ? strstr (url, "://") + 3 : url);
	label = gtk_label_new (text);
	gtk_label_set_xalign (GTK_LABEL (label), 0);
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 60);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);
	g_free (text);

	if (is_signed_or_encrypted (composer)) {
		label = gtk_label_new (_("The message is signed or encrypted; the files in Filr are not."));
		gtk_label_set_xalign (GTK_LABEL (label), 0);
		gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
		gtk_label_set_max_width_chars (GTK_LABEL (label), 60);
		gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);
	}

	scrolled = gtk_scrolled_window_new (NULL, NULL);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (scrolled), TRUE);
	gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (scrolled), 300);
	list = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
	gtk_container_add (GTK_CONTAINER (scrolled), list);
	gtk_box_pack_start (GTK_BOX (box), scrolled, TRUE, TRUE, 0);

	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];
		gchar *size = g_format_size (item->size);
		GtkWidget *check;

		text = g_strdup_printf ("%s (%s)", item->name, size);
		check = gtk_check_button_new_with_label (text);
		gtk_label_set_ellipsize (GTK_LABEL (gtk_bin_get_child (GTK_BIN (check))), PANGO_ELLIPSIZE_MIDDLE);
		gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (check), item->chosen);
		gtk_box_pack_start (GTK_BOX (list), check, FALSE, FALSE, 0);
		g_ptr_array_add (checks, check);
		g_free (text);
		g_free (size);
	}
	g_object_set_data (G_OBJECT (dialog), "checks", checks);
	for (ii = 0; ii < checks->len; ii++)
		g_signal_connect (checks->pdata[ii], "toggled", G_CALLBACK (choice_toggled_cb), dialog);

	gtk_widget_show_all (box);
	response = gtk_dialog_run (GTK_DIALOG (dialog));
	for (ii = 0; ii < items->len; ii++)
		((Item *) items->pdata[ii])->chosen = gtk_toggle_button_get_active (checks->pdata[ii]);
	gtk_widget_destroy (dialog);
	g_ptr_array_unref (checks);

	return response;
}

/* The password typed by the user (free with e_util_safe_free_string()),
 * NULL when cancelled */
static gchar *
ask_password (EMsgComposer *composer,
	      const gchar *url,
	      const gchar *user,
	      const gchar *problem,
	      gboolean *remember)
{
	GtkWidget *dialog, *box, *label, *entry, *check;
	gchar *text, *password = NULL;

	dialog = gtk_dialog_new_with_buttons (_("Filr Password"), GTK_WINDOW (composer),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		_("_OK"), GTK_RESPONSE_OK,
		NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
	box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
	gtk_container_set_border_width (GTK_CONTAINER (box), 12);
	gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (dialog))), box, TRUE, TRUE, 0);

	if (problem) {
		label = gtk_label_new (problem);
		gtk_label_set_xalign (GTK_LABEL (label), 0);
		gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);
	}
	text = g_strdup_printf (_("Password of %s on %s:"), user, strstr (url, "://") ? strstr (url, "://") + 3 : url);
	label = gtk_label_new (text);
	gtk_label_set_xalign (GTK_LABEL (label), 0);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);
	g_free (text);

	entry = gtk_entry_new ();
	gtk_entry_set_visibility (GTK_ENTRY (entry), FALSE);
	gtk_entry_set_input_purpose (GTK_ENTRY (entry), GTK_INPUT_PURPOSE_PASSWORD);
	gtk_entry_set_activates_default (GTK_ENTRY (entry), TRUE);
	gtk_label_set_mnemonic_widget (GTK_LABEL (label), entry);
	gtk_box_pack_start (GTK_BOX (box), entry, FALSE, FALSE, 0);
	check = gtk_check_button_new_with_mnemonic (_("_Remember the password in the keyring"));
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (check), TRUE);
	gtk_box_pack_start (GTK_BOX (box), check, FALSE, FALSE, 0);

	gtk_widget_show_all (box);
	gtk_widget_grab_focus (entry);
	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK && *gtk_entry_get_text (GTK_ENTRY (entry)))
		password = g_strdup (gtk_entry_get_text (GTK_ENTRY (entry)));
	*remember = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (check));
	gtk_widget_destroy (dialog);

	return password;
}

/* ------------------------------------------------------------------ */
/* The upload */

typedef struct {
	gchar *url;
	gchar *user;
	ESourceRegistry *registry;	/* for the password of the GroupWise account */
	ESource *identity;
	gchar *certificate;	/* fingerprint of an accepted certificate */
	gchar *refused_pem;	/* the certificate that was not trusted */
	GTlsCertificateFlags refused_errors;
	gchar *password;	/* typed by the user, NULL: from the keyring */
	gboolean remember;
	GPtrArray *items;	/* not owned; the thread sets Item.file */

	GMutex lock;		/* of the progress */
	gchar *status;
	guint64 done, current, total;
} Upload;

typedef struct {
	Upload *upload;
	GCancellable *cancellable;
	GMainLoop *loop;
	GtkWidget *dialog, *label, *bar;
	GError *error;
} Runner;

static void
upload_progress_cb (guint64 sent,
		    guint64 total,
		    gpointer user_data)
{
	Upload *upload = user_data;

	g_mutex_lock (&upload->lock);
	upload->current = sent;
	g_mutex_unlock (&upload->lock);
}

static gboolean
write_part_sync (CamelMimePart *part,
		 GFile *file,
		 GCancellable *cancellable,
		 GError **error)
{
	CamelDataWrapper *content = camel_medium_get_content (CAMEL_MEDIUM (part));
	GFileOutputStream *output = g_file_replace (file, NULL, FALSE, G_FILE_CREATE_PRIVATE, cancellable, error);
	gssize written;

	if (!output)
		return FALSE;

	/* A message or a multipart has no encoding of its own to take away */
	if (CAMEL_IS_MEDIUM (content) || CAMEL_IS_MULTIPART (content))
		written = camel_data_wrapper_write_to_output_stream_sync (content, G_OUTPUT_STREAM (output), cancellable, error);
	else
		written = camel_data_wrapper_decode_to_output_stream_sync (content, G_OUTPUT_STREAM (output), cancellable, error);
	if (written >= 0 && !g_output_stream_close (G_OUTPUT_STREAM (output), cancellable, error))
		written = -1;
	g_object_unref (output);

	return written >= 0;
}

static void
delete_files_sync (EGwFilr *filr,
		   GPtrArray *items)
{
	guint ii;

	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];
		GError *error = NULL;

		if (!item->file)
			continue;
		/* also after a cancel */
		if (!e_gw_filr_delete_sync (filr, item->file->file_id, NULL, &error)) {
			g_warning ("GroupWise: “%s” stays in Filr: %s", item->file->name, error->message);
			g_clear_error (&error);
		}
		g_clear_pointer (&item->file, e_gw_filr_file_free);
	}
}

typedef struct {
	gchar *url, *user, *password;
	gboolean remember;
} Keep;

static void
keep_free (Keep *keep)
{
	g_free (keep->url);
	g_free (keep->user);
	e_util_safe_free_string (keep->password);
	g_free (keep);
}

static void
keep_thread (GTask *task,
	     gpointer source_object,
	     gpointer task_data,
	     GCancellable *cancellable)
{
	Keep *keep = task_data;
	GError *error = NULL;

	if (!e_groupwise_filr_store_password_sync (keep->url, keep->user, keep->password, keep->remember, NULL, &error)) {
		g_warning ("GroupWise: the Filr password is not kept: %s", error ? error->message : "?");
		g_clear_error (&error);
	}
	g_task_return_boolean (task, TRUE);
}

/* Not in the thread of the upload: a locked keyring waits for the user */
static void
keep_password (Upload *upload)
{
	Keep *keep = g_new0 (Keep, 1);
	GTask *task = g_task_new (NULL, NULL, NULL, NULL);

	keep->url = g_strdup (upload->url);
	keep->user = g_strdup (upload->user);
	keep->password = g_strdup (upload->password);
	keep->remember = upload->remember;
	g_task_set_task_data (task, keep, (GDestroyNotify) keep_free);
	g_task_run_in_thread (task, keep_thread);
	g_object_unref (task);
}

static gboolean
upload_items_sync (Upload *upload,
		   EGwFilr *filr,
		   const gchar *directory,
		   GCancellable *cancellable,
		   GError **error)
{
	EGwFilrInfo *info;
	GFile *temp;
	gchar *path;
	gboolean success = TRUE;
	guint ii;

	info = e_gw_filr_get_info_sync (filr, cancellable, error);
	if (!info)
		return FALSE;

	/* The password is right */
	if (upload->password)
		keep_password (upload);

	if (e_groupwise_filr_policy_problem (info)) {
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, e_groupwise_filr_policy_problem (info));
		e_gw_filr_info_free (info);
		return FALSE;
	}

	path = g_build_filename (directory, "attachment", NULL);
	temp = g_file_new_for_path (path);
	for (ii = 0; success && ii < upload->items->len; ii++) {
		Item *item = upload->items->pdata[ii];

		if (!item->chosen)
			continue;

		g_mutex_lock (&upload->lock);
		g_free (upload->status);
		upload->status = g_strdup_printf (_("Uploading “%s” to Filr…"), item->name);
		upload->current = 0;
		g_mutex_unlock (&upload->lock);

		success = write_part_sync (item->part, temp, cancellable, error);
		if (success) {
			item->file = e_gw_filr_upload_sync (filr, info->folder_id, item->name, temp,
				upload_progress_cb, upload, cancellable, error);
			success = item->file && e_gw_filr_share_sync (filr, item->file, info->days_to_expire, cancellable, error);
		}

		g_mutex_lock (&upload->lock);
		upload->done += item->size;
		upload->current = 0;
		g_mutex_unlock (&upload->lock);
	}
	g_file_delete (temp, NULL, NULL);
	g_object_unref (temp);
	g_free (path);
	e_gw_filr_info_free (info);

	if (success && g_cancellable_set_error_if_cancelled (cancellable, error))
		success = FALSE;
	if (!success)
		delete_files_sync (filr, upload->items);

	return success;
}

static void
upload_thread (GTask *task,
	       gpointer source_object,
	       gpointer task_data,
	       GCancellable *cancellable)
{
	Upload *upload = task_data;
	EGwFilr *filr = NULL;
	GError *error = NULL;
	gchar *password, *directory;
	gboolean success = FALSE;

	password = upload->password ? g_strdup (upload->password) :
		e_groupwise_filr_lookup_password_sync (upload->url, upload->user, upload->registry, upload->identity, cancellable);
	if (password && *password)
		filr = e_gw_filr_new (upload->url, upload->user, password, &error);
	if (filr)
		e_gw_filr_set_trusted_certificate (filr, upload->certificate);
	else
		/* makes the caller ask for it */
		g_set_error_literal (&error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, "");
	e_util_safe_free_string (password);

	directory = filr ? g_dir_make_tmp ("evolution-groupwise-XXXXXX", &error) : NULL;
	if (directory) {
		success = upload_items_sync (upload, filr, directory, cancellable, &error);
		g_rmdir (directory);
		g_free (directory);
	}
	if (filr && g_error_matches (error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE)) {
		g_free (upload->refused_pem);
		upload->refused_pem = e_gw_filr_dup_refused_certificate (filr, &upload->refused_errors);
	}
	e_gw_filr_free (filr);

	if (success)
		g_task_return_boolean (task, TRUE);
	else
		g_task_return_error (task, error);
}

static void
upload_done_cb (GObject *source_object,
		GAsyncResult *result,
		gpointer user_data)
{
	Runner *runner = user_data;

	g_task_propagate_boolean (G_TASK (result), &runner->error);
	g_main_loop_quit (runner->loop);
}

static gboolean
upload_update_cb (gpointer user_data)
{
	Runner *runner = user_data;
	Upload *upload = runner->upload;

	g_mutex_lock (&upload->lock);
	if (upload->status) {
		if (!g_cancellable_is_cancelled (runner->cancellable))
			gtk_label_set_text (GTK_LABEL (runner->label), upload->status);
		gtk_progress_bar_set_fraction (GTK_PROGRESS_BAR (runner->bar),
			MIN (1.0, (upload->done + upload->current) / (gdouble) MAX (upload->total, 1)));
	} else {
		gtk_progress_bar_pulse (GTK_PROGRESS_BAR (runner->bar));
	}
	g_mutex_unlock (&upload->lock);

	return G_SOURCE_CONTINUE;
}

static void
upload_cancel (Runner *runner)
{
	g_cancellable_cancel (runner->cancellable);
	gtk_label_set_text (GTK_LABEL (runner->label), _("Cancelling…"));
	gtk_dialog_set_response_sensitive (GTK_DIALOG (runner->dialog), GTK_RESPONSE_CANCEL, FALSE);
}

static void
upload_response_cb (GtkDialog *dialog,
		    gint response,
		    Runner *runner)
{
	upload_cancel (runner);
}

/* The window goes when the thread is done, not before */
static gboolean
upload_delete_event_cb (GtkWidget *dialog,
			GdkEvent *event,
			Runner *runner)
{
	upload_cancel (runner);

	return TRUE;
}

/* Uploads in a thread behind a window with the progress */
static gboolean
run_upload (EMsgComposer *composer,
	    Upload *upload,
	    GError **error)
{
	Runner runner = { 0 };
	GtkWidget *box;
	GTask *task;
	guint update_id;

	runner.upload = upload;
	runner.cancellable = g_cancellable_new ();
	runner.loop = g_main_loop_new (NULL, FALSE);
	runner.dialog = gtk_dialog_new_with_buttons (_("Attachments as Filr Links"), GTK_WINDOW (composer),
		GTK_DIALOG_MODAL, _("_Cancel"), GTK_RESPONSE_CANCEL, NULL);
	gtk_window_set_default_size (GTK_WINDOW (runner.dialog), 420, -1);
	box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
	gtk_container_set_border_width (GTK_CONTAINER (box), 12);
	gtk_box_pack_start (GTK_BOX (gtk_dialog_get_content_area (GTK_DIALOG (runner.dialog))), box, TRUE, TRUE, 0);
	runner.label = gtk_label_new (_("Connecting to Filr…"));
	gtk_label_set_xalign (GTK_LABEL (runner.label), 0);
	gtk_label_set_ellipsize (GTK_LABEL (runner.label), PANGO_ELLIPSIZE_MIDDLE);
	gtk_box_pack_start (GTK_BOX (box), runner.label, FALSE, FALSE, 0);
	runner.bar = gtk_progress_bar_new ();
	gtk_box_pack_start (GTK_BOX (box), runner.bar, FALSE, FALSE, 0);
	g_signal_connect (runner.dialog, "delete-event", G_CALLBACK (upload_delete_event_cb), &runner);
	g_signal_connect (runner.dialog, "response", G_CALLBACK (upload_response_cb), &runner);
	gtk_widget_show_all (runner.dialog);

	update_id = g_timeout_add (100, upload_update_cb, &runner);
	task = g_task_new (NULL, runner.cancellable, upload_done_cb, &runner);
	/* The thread says itself whether it was cancelled in time */
	g_task_set_check_cancellable (task, FALSE);
	g_task_set_task_data (task, upload, NULL);
	g_task_run_in_thread (task, upload_thread);
	g_object_unref (task);
	g_main_loop_run (runner.loop);

	g_source_remove (update_id);
	gtk_widget_destroy (runner.dialog);
	g_main_loop_unref (runner.loop);
	g_object_unref (runner.cancellable);

	if (runner.error) {
		g_propagate_error (error, runner.error);
		return FALSE;
	}

	return TRUE;
}

/* Evolution's question about a certificate the system does not trust (a
 * self-signed one), as for the POA. Accepted for good, its fingerprint is
 * kept with the account. FALSE: not accepted. */
static gboolean
accept_certificate (EMsgComposer *composer,
		    CamelGroupwiseSettings *settings,
		    Upload *upload)
{
	ETrustPromptResponse response;
	GUri *uri = g_uri_parse (upload->url, G_URI_FLAGS_NONE, NULL);
	gchar *fingerprint;

	response = e_trust_prompt_run_modal (GTK_WINDOW (composer), NULL, _("Filr"),
		uri ? g_uri_get_host (uri) : upload->url, upload->refused_pem, upload->refused_errors, NULL);
	g_clear_pointer (&uri, g_uri_unref);
	fingerprint = e_gw_certificate_fingerprint_from_pem (upload->refused_pem);
	g_clear_pointer (&upload->refused_pem, g_free);

	if (!fingerprint || (response != E_TRUST_PROMPT_RESPONSE_ACCEPT &&
			     response != E_TRUST_PROMPT_RESPONSE_ACCEPT_TEMPORARILY)) {
		g_free (fingerprint);
		return FALSE;
	}

	if (response == E_TRUST_PROMPT_RESPONSE_ACCEPT && upload->registry && upload->identity) {
		const gchar *extension_name = e_source_camel_get_extension_name ("groupwise");
		ESource *source = e_source_registry_find_extension (upload->registry, upload->identity, extension_name);

		camel_groupwise_settings_set_filr_certificate (settings, fingerprint);
		if (source) {
			CamelSettings *own = e_source_camel_get_settings (e_source_get_extension (source, extension_name));

			if (CAMEL_IS_GROUPWISE_SETTINGS (own))
				camel_groupwise_settings_set_filr_certificate (CAMEL_GROUPWISE_SETTINGS (own), fingerprint);
			e_source_write (source, NULL, NULL, NULL);
			g_object_unref (source);
		}
	}

	g_free (upload->certificate);
	upload->certificate = fingerprint;

	return TRUE;
}

/* Uploads the chosen items and asks for the password when it is needed.
 * FALSE: cancelled, or the user saw the error. */
static gboolean
upload_items (EMsgComposer *composer,
	      CamelGroupwiseSettings *settings,
	      GPtrArray *items,
	      gboolean sending)
{
	Upload upload = { 0 };
	GError *error = NULL;
	gboolean success;
	guint ii;

	upload.url = camel_groupwise_settings_dup_filr_url (settings);
	upload.user = dup_filr_user (settings);
	if (!upload.user) {
		show_error (composer, _("The user name for Filr is missing"),
			_("Enter it in the GroupWise Settings of the account, tab Filr."));
		g_free (upload.url);
		return FALSE;
	}
	upload.items = items;
	upload.registry = g_object_ref (e_shell_get_registry (e_msg_composer_get_shell (composer)));
	upload.identity = ref_identity (composer);
	upload.certificate = camel_groupwise_settings_dup_filr_certificate (settings);
	g_mutex_init (&upload.lock);
	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];

		if (item->chosen)
			upload.total += item->size;
	}

	while (!(success = run_upload (composer, &upload, &error)) &&
	       (g_error_matches (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED) ||
		(g_error_matches (error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE) && upload.refused_pem))) {
		if (error->domain == G_TLS_ERROR) {
			if (!accept_certificate (composer, settings, &upload))
				break;
		} else {
			e_util_safe_free_string (upload.password);
			upload.password = ask_password (composer, upload.url, upload.user,
				*error->message ? error->message : NULL, &upload.remember);
			if (!upload.password)
				break;
		}
		g_clear_error (&error);
		g_clear_pointer (&upload.status, g_free);
		upload.done = upload.current = 0;
	}

	if (error && !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED) &&
	    !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
		show_error (composer, sending ? _("The message was not sent: the attachments cannot be uploaded to Filr") :
			_("The attachments cannot be uploaded to Filr"), error->message);

	g_clear_error (&error);
	e_util_safe_free_string (upload.password);
	g_free (upload.url);
	g_free (upload.user);
	g_free (upload.status);
	g_clear_object (&upload.registry);
	g_clear_object (&upload.identity);
	g_free (upload.certificate);
	g_free (upload.refused_pem);
	g_mutex_clear (&upload.lock);

	return success;
}

/* ------------------------------------------------------------------ */
/* The links in the text */

/* Puts the caret into a new paragraph below the user's own text: before the
 * signature or the quoted message (with its line "On … wrote:"), else at the
 * end. Uses EvoEditor of Evolution's WebKit editor. */
#define CARET_SCRIPT \
	"(function() {" \
	"  var node, target = null;" \
	"  for (node = document.body.firstElementChild; node && !target; node = node.nextElementSibling) {" \
	"    if (node.classList.contains('-x-evo-signature-wrapper'))" \
	"      target = node;" \
	"    else if (node.tagName == 'BLOCKQUOTE' && node.getAttribute('type') == 'cite') {" \
	"      var before = node.previousElementSibling;" \
	"      target = before && /:\\s*$/.test(before.textContent) ? before : node;" \
	"    }" \
	"  }" \
	"  EvoEditor.insertEmptyParagraphBefore(target);" \
	"  node = target ? target.previousElementSibling : document.body.lastElementChild;" \
	"  document.getSelection().setPosition(node, 0);" \
	"})();"

static void
insert_links (EMsgComposer *composer,
	      GPtrArray *items)
{
	EHTMLEditor *html_editor = e_msg_composer_get_editor (composer);
	EContentEditor *editor = e_html_editor_get_content_editor (html_editor);
	GString *html = g_string_new (NULL), *plain = g_string_new (NULL), *markdown = g_string_new (NULL);
	GType webkit_type = g_type_from_name ("EWebKitEditor");
	gchar *intro = NULL, *escaped;
	gint64 expires = 0;
	guint ii, n_files = 0;

	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];

		if (!item->file)
			continue;
		n_files++;
		if (item->file->expires && (!expires || item->file->expires < expires))
			expires = item->file->expires;
	}
	if (expires) {
		GDateTime *time = g_date_time_new_from_unix_local (expires);
		gchar *date = g_date_time_format (time, "%x");

		/* Translators: goes into the mail; %s is a date */
		intro = g_strdup_printf (g_dngettext (GETTEXT_PACKAGE, "Attached file, to download until %s:",
			"Attached files, to download until %s:", n_files), date);
		g_free (date);
		g_date_time_unref (time);
	} else {
		intro = g_strdup (g_dngettext (GETTEXT_PACKAGE, "Attached file, to download:",
			"Attached files, to download:", n_files));
	}

	escaped = g_markup_escape_text (intro, -1);
	g_string_append_printf (html, "<div><br></div><div>%s</div>", escaped);
	g_string_append_printf (plain, "\n%s\n", intro);
	g_string_append_printf (markdown, "\n\n%s\n\n", intro);
	g_free (escaped);
	g_free (intro);

	/* The address is always to be seen: the plain text part has no links */
	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];
		gchar *size, *line;

		if (!item->file)
			continue;
		size = g_format_size (item->size);
		line = g_markup_printf_escaped ("<div>%s (%s):</div><div><a href=\"%s\">%s</a></div>",
			item->name, size, item->file->url, item->file->url);
		g_string_append (html, line);
		g_string_append_printf (plain, "%s (%s):\n%s\n", item->name, size, item->file->url);
		g_string_append_printf (markdown, "- %s (%s): <%s>\n", item->name, size, item->file->url);
		g_free (line);
		g_free (size);
	}
	g_string_append (html, "<div><br></div>");

	if (webkit_type && G_TYPE_CHECK_INSTANCE_TYPE (editor, webkit_type)) {
		e_web_view_jsc_run_script (WEBKIT_WEB_VIEW (editor), NULL, CARET_SCRIPT);
		if (e_html_editor_get_mode (html_editor) == E_CONTENT_EDITOR_MODE_HTML)
			e_content_editor_insert_content (editor, html->str, E_CONTENT_EDITOR_INSERT_TEXT_HTML);
		else
			/* EvoEditor loses HTML of several lines here */
			e_content_editor_insert_content (editor, plain->str, E_CONTENT_EDITOR_INSERT_TEXT_PLAIN);
	} else {
		/* The Markdown editor has no way to move the caret */
		e_content_editor_insert_content (editor, markdown->str, E_CONTENT_EDITOR_INSERT_TEXT_PLAIN);
	}
	g_string_free (html, TRUE);
	g_string_free (plain, TRUE);
	g_string_free (markdown, TRUE);
}

typedef struct {
	GMainLoop *loop;
	EContentEditorContentHash *hash;
} Content;

static void
content_ready_cb (GObject *source_object,
		  GAsyncResult *result,
		  gpointer user_data)
{
	Content *content = user_data;
	GError *error = NULL;

	content->hash = e_content_editor_get_content_finish (E_CONTENT_EDITOR (source_object), result, &error);
	if (error) {
		g_warning ("GroupWise: cannot read the text: %s", error->message);
		g_clear_error (&error);
	}
	g_main_loop_quit (content->loop);
}

/* Reads the text like the composer does it for sending */
static EContentEditorContentHash *
read_content (EMsgComposer *composer)
{
	EContentEditor *editor = e_html_editor_get_content_editor (e_msg_composer_get_editor (composer));
	CamelInternetAddress *from = e_msg_composer_get_from (composer);
	Content content = { g_main_loop_new (NULL, FALSE), NULL };
	const gchar *address = NULL, *domain = NULL;

	if (from && camel_internet_address_get (from, 0, NULL, &address) && address)
		domain = strchr (address, '@');

	gtk_widget_set_sensitive (GTK_WIDGET (composer), FALSE);
	e_content_editor_get_content (editor, E_CONTENT_EDITOR_GET_ALL, domain && domain[1] ? domain + 1 : "localhost",
		NULL, content_ready_cb, &content);
	g_main_loop_run (content.loop);
	gtk_widget_set_sensitive (GTK_WIDGET (composer), TRUE);

	g_main_loop_unref (content.loop);
	g_clear_object (&from);

	return content.hash;
}

static gboolean
content_has_links (EContentEditorContentHash *hash,
		   GPtrArray *items)
{
	const gchar *text = hash ? e_content_editor_util_get_content_data (hash, E_CONTENT_EDITOR_GET_TO_SEND_PLAIN) : NULL;
	guint ii;

	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];

		if (item->file && (!text || !strstr (text, item->file->url)))
			return FALSE;
	}

	return TRUE;
}

/* Gives the composer the new text for the message it is about to build */
static void
replace_content (EMsgComposer *composer,
		 EContentEditorContentHash *hash)
{
	EContentEditorContentHash *own = e_msg_composer_get_content_hash (composer);
	guint flag;

	for (flag = E_CONTENT_EDITOR_GET_INLINE_IMAGES; flag <= E_CONTENT_EDITOR_GET_TO_SEND_PLAIN; flag <<= 1) {
		GDestroyNotify destroy = NULL;
		gpointer data = e_content_editor_util_steal_content_data (hash, flag, &destroy);

		if (data)
			e_content_editor_util_take_content_data (own, flag, data, destroy);
	}
}

typedef struct {
	gchar *url, *user;
	gchar *certificate;
	ESourceRegistry *registry;
	ESource *identity;
	GPtrArray *items;
} Cleanup;

static void
cleanup_free (Cleanup *cleanup)
{
	g_free (cleanup->url);
	g_free (cleanup->user);
	g_free (cleanup->certificate);
	g_clear_object (&cleanup->registry);
	g_clear_object (&cleanup->identity);
	g_ptr_array_unref (cleanup->items);
	g_free (cleanup);
}

static void
cleanup_thread (GTask *task,
		gpointer source_object,
		gpointer task_data,
		GCancellable *cancellable)
{
	Cleanup *cleanup = task_data;
	gchar *password = e_groupwise_filr_lookup_password_sync (cleanup->url, cleanup->user,
		cleanup->registry, cleanup->identity, NULL);
	EGwFilr *filr = password ? e_gw_filr_new (cleanup->url, cleanup->user, password, NULL) : NULL;

	if (filr)
		e_gw_filr_set_trusted_certificate (filr, cleanup->certificate);
	if (filr)
		delete_files_sync (filr, cleanup->items);
	e_gw_filr_free (filr);
	e_util_safe_free_string (password);
	g_task_return_boolean (task, TRUE);
}

/* Deletes uploaded files nobody gets a link to, in the background */
static void
cleanup_files (EMsgComposer *composer,
	       CamelGroupwiseSettings *settings,
	       GPtrArray *items)
{
	Cleanup *cleanup = g_new0 (Cleanup, 1);
	GTask *task = g_task_new (NULL, NULL, NULL, NULL);

	cleanup->url = camel_groupwise_settings_dup_filr_url (settings);
	cleanup->user = dup_filr_user (settings);
	cleanup->registry = g_object_ref (e_shell_get_registry (e_msg_composer_get_shell (composer)));
	cleanup->identity = ref_identity (composer);
	cleanup->certificate = camel_groupwise_settings_dup_filr_certificate (settings);
	cleanup->items = g_ptr_array_ref (items);
	g_task_set_task_data (task, cleanup, (GDestroyNotify) cleanup_free);
	if (cleanup->url && cleanup->user)
		g_task_run_in_thread (task, cleanup_thread);
	g_object_unref (task);
}

/* Uploads the chosen items and puts links in their place.
 * FALSE: nothing changed, or the user saw the error. */
static gboolean
replace_attachments (EMsgComposer *composer,
		     CamelGroupwiseSettings *settings,
		     GPtrArray *items,
		     gboolean sending)
{
	EAttachmentStore *store = e_attachment_view_get_store (e_msg_composer_get_attachment_view (composer));
	EContentEditorContentHash *hash;
	gboolean success;
	guint ii;

	if (!upload_items (composer, settings, items, sending))
		return FALSE;

	insert_links (composer, items);

	/* No attachment goes before its link is in the text that is sent */
	hash = read_content (composer);
	success = content_has_links (hash, items);
	if (success) {
		if (sending)
			replace_content (composer, hash);
		for (ii = 0; ii < items->len; ii++) {
			Item *item = items->pdata[ii];

			if (item->file)
				e_attachment_store_remove_attachment (store, item->attachment);
		}
	}
	if (hash)
		e_content_editor_util_free_content_hash (hash);
	if (!success) {
		cleanup_files (composer, settings, items);
		show_error (composer, _("The links to the files in Filr cannot be put into the text"),
			_("The attachments are still there; nothing was sent."));
	}

	return success;
}

static gboolean
presend_cb (EMsgComposer *composer,
	    EGroupwiseFilr *extension)
{
	CamelGroupwiseSettings *settings;
	GPtrArray *items;
	guint64 limit, total = 0;
	gboolean any = FALSE, proceed = TRUE;
	guint ii;

	if (is_signed_or_encrypted (composer))
		return TRUE;
	settings = ref_filr_settings (composer);
	if (!settings)
		return TRUE;

	limit = (guint64) camel_groupwise_settings_get_filr_limit (settings) * MEGABYTE;
	items = collect_items (composer);
	for (ii = 0; ii < items->len; ii++) {
		Item *item = items->pdata[ii];

		total += item->size;
		item->chosen = item->size > limit;
		any = any || item->chosen;
	}

	if (total > limit) {
		gchar *url = camel_groupwise_settings_dup_filr_url (settings);
		gint response;

		/* Together they are too large */
		for (ii = 0; !any && ii < items->len; ii++)
			((Item *) items->pdata[ii])->chosen = TRUE;

		g_object_ref (composer);
		response = ask_items (composer, items, url, camel_groupwise_settings_get_filr_limit (settings), TRUE);
		if (response == GTK_RESPONSE_ACCEPT)
			proceed = replace_attachments (composer, settings, items, TRUE);
		else
			proceed = response == GTK_RESPONSE_REJECT;
		g_object_unref (composer);
		g_free (url);
	}

	g_ptr_array_unref (items);
	g_object_unref (settings);

	return proceed;
}

static void
action_filr_cb (EUIAction *action,
		GVariant *parameter,
		gpointer user_data)
{
	EMsgComposer *composer = g_object_ref (get_composer (user_data));
	CamelGroupwiseSettings *settings = ref_filr_settings (composer);
	GPtrArray *items = collect_items (composer);
	guint ii;

	if (!settings) {
		show_error (composer, _("Filr is not set up for this account"),
			_("Enter the address of the Filr server in the GroupWise Settings of the account, tab Filr."));
	} else if (!items->len) {
		show_error (composer, _("The message has no attachments"),
			_("Attach the files first; links then take their place."));
	} else {
		gchar *url = camel_groupwise_settings_dup_filr_url (settings);

		for (ii = 0; ii < items->len; ii++)
			((Item *) items->pdata[ii])->chosen = TRUE;
		if (ask_items (composer, items, url, 0, FALSE) == GTK_RESPONSE_ACCEPT) {
			replace_attachments (composer, settings, items, FALSE);
			e_content_editor_grab_focus (e_html_editor_get_content_editor (e_msg_composer_get_editor (composer)));
		}
		g_free (url);
	}

	g_ptr_array_unref (items);
	g_clear_object (&settings);
	g_object_unref (composer);
}

/* The context menu of the attachments: the selected ones as links, whatever
 * their size (some recipients do not accept certain attachments) */
static void
collect_views (GtkWidget *widget,
	       gpointer user_data)
{
	if (E_IS_ATTACHMENT_VIEW (widget) && !E_IS_ATTACHMENT_PANED (widget))
		g_ptr_array_add (user_data, widget);
	if (GTK_IS_CONTAINER (widget))
		gtk_container_forall (GTK_CONTAINER (widget), collect_views, user_data);
}

/* The icon view and the tree view of the attachment bar: each has its own
 * actions and context menu (the bar itself shares those of the icon view) */
static GPtrArray *
attachment_views (EMsgComposer *composer)
{
	GPtrArray *views = g_ptr_array_new ();

	collect_views (GTK_WIDGET (e_msg_composer_get_attachment_view (composer)), views);

	return views;
}

static void
action_filr_attachment_cb (EUIAction *action,
			   GVariant *parameter,
			   gpointer user_data)
{
	EAttachmentView *view = user_data;	/* where the menu was opened */
	GtkWidget *toplevel = gtk_widget_get_toplevel (GTK_WIDGET (view));
	EMsgComposer *composer;
	CamelGroupwiseSettings *settings;
	GList *selected;

	if (!E_IS_MSG_COMPOSER (toplevel))
		return;
	composer = g_object_ref (E_MSG_COMPOSER (toplevel));
	settings = ref_filr_settings (composer);
	selected = e_attachment_view_get_selected_attachments (view);
	GPtrArray *items = settings && selected ? collect_items (composer) : NULL;
	gboolean any = FALSE;
	guint ii;

	for (ii = 0; items && ii < items->len; ii++) {
		Item *item = items->pdata[ii];

		item->chosen = g_list_find (selected, item->attachment) != NULL;
		any = any || item->chosen;
	}

	if (!settings) {
		show_error (composer, _("Filr is not set up for this account"),
			_("Enter the address of the Filr server in the GroupWise Settings of the account, tab Filr."));
	} else if (any) {
		gboolean proceed = TRUE;

		/* Signed or encrypted: the list says the files are neither */
		if (is_signed_or_encrypted (composer)) {
			gchar *url = camel_groupwise_settings_dup_filr_url (settings);

			proceed = ask_items (composer, items, url, 0, FALSE) == GTK_RESPONSE_ACCEPT;
			g_free (url);
		}
		if (proceed && replace_attachments (composer, settings, items, FALSE))
			e_content_editor_grab_focus (e_html_editor_get_content_editor (e_msg_composer_get_editor (composer)));
	}

	if (items)
		g_ptr_array_unref (items);
	g_list_free_full (selected, g_object_unref);
	g_clear_object (&settings);
	g_object_unref (composer);
}

/* The menu items are there while a GroupWise account with Filr sends */
static void
identity_changed_cb (EComposerHeaderTable *table,
		     GParamSpec *param,
		     EGroupwiseFilr *extension)
{
	EMsgComposer *composer = get_composer (extension);
	CamelGroupwiseSettings *settings = ref_filr_settings (composer);
	EUIManager *ui_manager = e_html_editor_get_ui_manager (e_msg_composer_get_editor (composer));
	EUIAction *action = e_ui_manager_get_action (ui_manager, FILR_ACTION);
	GPtrArray *views;
	guint ii;

	if (action)
		e_ui_action_set_visible (action, settings != NULL);
	views = attachment_views (composer);
	for (ii = 0; ii < views->len; ii++) {
		action = e_attachment_view_get_action (views->pdata[ii], FILR_ATTACHMENT_ACTION);
		if (action)
			e_ui_action_set_visible (action, settings != NULL);
	}
	g_ptr_array_unref (views);
	g_clear_object (&settings);
}

/* ------------------------------------------------------------------ */
/* Files whose links have expired */

#define EXPIRED_FIRST_SECONDS 120
#define EXPIRED_CHECK_SECONDS (60 * 60)
#define EXPIRED_EVERY_SECONDS (24 * 60 * 60)

typedef struct {
	gchar *url, *user, *certificate;
	ESourceRegistry *registry;
	ESource *account;
} Expired;

static void
expired_free (Expired *expired)
{
	g_free (expired->url);
	g_free (expired->user);
	g_free (expired->certificate);
	g_clear_object (&expired->registry);
	g_clear_object (&expired->account);
	g_free (expired);
}

static void
expired_thread (GTask *task,
		gpointer source_object,
		gpointer task_data,
		GCancellable *cancellable)
{
	Expired *expired = task_data;
	EGwFilr *filr = NULL;
	EGwFilrInfo *info = NULL;
	GError *error = NULL;
	gchar *password;
	guint removed = 0;

	/* Only with a password there is: nobody is asked */
	password = e_groupwise_filr_lookup_password_sync (expired->url, expired->user,
		expired->registry, expired->account, NULL);
	if (password && *password)
		filr = e_gw_filr_new (expired->url, expired->user, password, &error);
	e_util_safe_free_string (password);
	if (filr) {
		e_gw_filr_set_trusted_certificate (filr, expired->certificate);
		info = e_gw_filr_get_info_sync (filr, NULL, &error);
	}

	if (info && info->folder_id &&
	    e_gw_filr_remove_expired_sync (filr, info->folder_id, g_get_real_time () / G_USEC_PER_SEC,
					   &removed, NULL, &error))
		g_debug ("filr: %u files with expired links deleted on %s", removed, expired->url);
	else
		g_debug ("filr: files with expired links on %s stay: %s", expired->url,
			error ? error->message : filr ? "no folder for mail attachments" : "no password");

	g_clear_error (&error);
	e_gw_filr_info_free (info);
	e_gw_filr_free (filr);
	g_task_return_boolean (task, TRUE);
}

static gboolean
remove_expired_cb (gpointer user_data)
{
	static gint64 last_run;
	ESourceRegistry *registry = user_data;
	EShell *shell = e_shell_get_default ();
	GHashTable *seen;
	GList *sources, *link;
	gint64 now = g_get_monotonic_time () / G_USEC_PER_SEC;

	if ((last_run && now - last_run < EXPIRED_EVERY_SECONDS) || (shell && !e_shell_get_online (shell)))
		return G_SOURCE_CONTINUE;
	last_run = now;

	/* Accounts with the same server and user: once */
	seen = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
	sources = e_source_registry_list_enabled (registry, E_SOURCE_EXTENSION_MAIL_ACCOUNT);
	for (link = sources; link; link = g_list_next (link)) {
		ESource *source = link->data;
		CamelGroupwiseSettings *settings;
		Expired *expired;
		GTask *task;
		gchar *key;

		if (g_strcmp0 (e_source_backend_get_backend_name (
				e_source_get_extension (source, E_SOURCE_EXTENSION_MAIL_ACCOUNT)), "groupwise") != 0)
			continue;
		settings = e_gw_backend_ref_settings (registry, source);
		if (!settings)
			continue;

		expired = g_new0 (Expired, 1);
		expired->url = camel_groupwise_settings_dup_filr_url (settings);
		expired->user = dup_filr_user (settings);
		expired->certificate = camel_groupwise_settings_dup_filr_certificate (settings);
		g_object_unref (settings);
		key = expired->url && expired->user ? g_strconcat (expired->user, "@", expired->url, NULL) : NULL;
		if (!key || !g_hash_table_add (seen, key)) {
			expired_free (expired);
			continue;
		}

		expired->registry = g_object_ref (registry);
		expired->account = g_object_ref (source);
		task = g_task_new (NULL, NULL, NULL, NULL);
		g_task_set_task_data (task, expired, (GDestroyNotify) expired_free);
		g_task_run_in_thread (task, expired_thread);
		g_object_unref (task);
	}
	g_list_free_full (sources, g_object_unref);
	g_hash_table_unref (seen);

	return G_SOURCE_CONTINUE;
}

static gboolean
remove_expired_first_cb (gpointer user_data)
{
	remove_expired_cb (user_data);
	/* then again, when it is time and Evolution is online */
	g_timeout_add_seconds_full (G_PRIORITY_DEFAULT_IDLE, EXPIRED_CHECK_SECONDS, remove_expired_cb,
		g_object_ref (user_data), g_object_unref);

	return G_SOURCE_REMOVE;
}

void
e_groupwise_filr_cleanup_start (ESourceRegistry *registry)
{
	static gboolean started;

	g_return_if_fail (E_IS_SOURCE_REGISTRY (registry));

	if (started)
		return;
	started = TRUE;

	/* Not while Evolution starts up */
	g_timeout_add_seconds_full (G_PRIORITY_DEFAULT_IDLE, EXPIRED_FIRST_SECONDS, remove_expired_first_cb,
		g_object_ref (registry), g_object_unref);
}

/* ------------------------------------------------------------------ */

static void
e_groupwise_filr_constructed (GObject *object)
{
	static const gchar *eui =
		"<eui>"
		  "<menu id='main-menu'>"
		    "<submenu action='options-menu'>"
		      "<separator/>"
		      "<item action='" FILR_ACTION "' text_only='true'/>"
		    "</submenu>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry entries[] = {
		{ FILR_ACTION,
		  NULL,
		  N_("Attachments as _Filr Links…"),
		  NULL,
		  N_("Upload the attachments to Filr and send links to them instead"),
		  action_filr_cb, NULL, NULL, NULL }
	};

	static const gchar *attachment_eui =
		"<eui>"
		  "<menu id='context'>"
		    "<placeholder id='custom-actions'>"
		      "<item action='" FILR_ATTACHMENT_ACTION "'/>"
		    "</placeholder>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry attachment_entries[] = {
		{ FILR_ATTACHMENT_ACTION,
		  NULL,
		  N_("Send as _Filr Link"),
		  NULL,
		  N_("Upload the selected attachments to Filr and send links to them instead"),
		  action_filr_attachment_cb, NULL, NULL, NULL }
	};

	EGroupwiseFilr *extension = (EGroupwiseFilr *) object;
	EMsgComposer *composer;
	EComposerHeaderTable *table;
	GPtrArray *views;
	guint ii;

	G_OBJECT_CLASS (e_groupwise_filr_parent_class)->constructed (object);

	composer = get_composer (extension);
	e_ui_manager_add_actions_with_eui_data (e_html_editor_get_ui_manager (e_msg_composer_get_editor (composer)),
		"groupwise-filr", GETTEXT_PACKAGE, entries, G_N_ELEMENTS (entries), extension, eui);
	views = attachment_views (composer);
	for (ii = 0; ii < views->len; ii++)
		e_ui_manager_add_actions_with_eui_data (e_attachment_view_get_ui_manager (views->pdata[ii]),
			"groupwise-filr-attachment", GETTEXT_PACKAGE, attachment_entries, G_N_ELEMENTS (attachment_entries),
			views->pdata[ii], attachment_eui);
	g_ptr_array_unref (views);

	table = e_msg_composer_get_header_table (composer);
	g_signal_connect_object (table, "notify::identity-uid", G_CALLBACK (identity_changed_cb), extension, 0);
	identity_changed_cb (table, NULL, extension);

	g_signal_connect_object (composer, "presend", G_CALLBACK (presend_cb), extension, 0);
}

static void
e_groupwise_filr_class_init (EGroupwiseFilrClass *class)
{
	G_OBJECT_CLASS (class)->constructed = e_groupwise_filr_constructed;
	E_EXTENSION_CLASS (class)->extensible_type = E_TYPE_MSG_COMPOSER;
}

static void
e_groupwise_filr_class_finalize (EGroupwiseFilrClass *class)
{
}

static void
e_groupwise_filr_init (EGroupwiseFilr *extension)
{
}

void
e_groupwise_filr_type_register (GTypeModule *type_module)
{
	e_groupwise_filr_register_type (type_module);
}
