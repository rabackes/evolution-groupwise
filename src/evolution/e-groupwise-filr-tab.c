/*
 * e-groupwise-filr-tab.c: GroupWise Settings > Filr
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
 * Where large attachments go as links (e-groupwise-filr.c): the Filr server,
 * the user name and the password there, and the size from which the composer
 * offers it. These are settings of the account in Evolution; the password
 * goes into the keyring. The check signs in and takes over the size the
 * administrator of Filr set for mail attachments. A certificate the system
 * does not trust (a self-signed one) the user may accept here, as for the
 * POA; its fingerprint is kept with the account.
 */

#include <glib/gi18n-lib.h>
#include <libedataserverui/libedataserverui.h>

#include "camel-groupwise-settings.h"
#include "e-gw-backend-utils.h"
#include "e-gw-filr.h"

#include "e-groupwise-filr.h"
#include "e-groupwise-settings-window.h"

typedef struct {
	GtkWidget *widget;
	GtkWidget *url, *user, *password, *limit;
	GtkWidget *check_button, *spinner, *result;
	ESourceRegistry *registry;
	ESource *source;
	gchar *default_user;		/* the one of the GroupWise account */
	gchar *old_url, *old_user;	/* as shown at first */
	guint old_limit;
	gchar *certificate;		/* fingerprint of an accepted certificate */
	gboolean certificate_new;	/* accepted for good in this dialog */
	GCancellable *cancellable;	/* of a check */
} FilrTab;

/* What the tab says; also the data of the check */
typedef struct {
	ESourceRegistry *registry;
	ESource *source;
	gchar *url;
	gchar *user;
	gchar *password;		/* NULL: as it is in the keyring */
	guint limit;
	gchar *certificate;		/* accepted, NULL: none */
	gboolean certificate_new;	/* to be kept with the account */

	/* Result of the check: a certificate that was not trusted */
	gchar *refused_pem;
	GTlsCertificateFlags refused_errors;
	gchar *host;
} FilrChanges;

static void
filr_free_changes (gpointer ptr)
{
	FilrChanges *changes = ptr;

	g_clear_object (&changes->registry);
	g_clear_object (&changes->source);
	g_free (changes->url);
	g_free (changes->user);
	e_util_safe_free_string (changes->password);
	g_free (changes->certificate);
	g_free (changes->refused_pem);
	g_free (changes->host);
	g_free (changes);
}

static FilrChanges *
read_fields (FilrTab *tab)
{
	FilrChanges *changes = g_new0 (FilrChanges, 1);
	const gchar *password = gtk_entry_get_text (GTK_ENTRY (tab->password));

	changes->registry = tab->registry ? g_object_ref (tab->registry) : NULL;
	changes->source = tab->source ? g_object_ref (tab->source) : NULL;
	changes->url = g_strstrip (g_strdup (gtk_entry_get_text (GTK_ENTRY (tab->url))));
	changes->user = g_strstrip (g_strdup (gtk_entry_get_text (GTK_ENTRY (tab->user))));
	if (!*changes->user && tab->default_user) {
		g_free (changes->user);
		changes->user = g_strdup (tab->default_user);
	}
	changes->password = *password ? g_strdup (password) : NULL;
	changes->limit = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (tab->limit));
	changes->certificate = g_strdup (tab->certificate);
	changes->certificate_new = tab->certificate_new;

	return changes;
}

/* ------------------------------------------------------------------ */
/* The check */

static void
check_thread (GTask *task,
	      gpointer source_object,
	      gpointer task_data,
	      GCancellable *cancellable)
{
	FilrChanges *data = task_data;
	EGwFilr *filr = NULL;
	EGwFilrInfo *info = NULL;
	GError *error = NULL;
	gchar *url, *password = NULL;

	url = e_gw_filr_normalize_url (data->url, &error);
	if (url) {
		password = data->password ? g_strdup (data->password) :
			e_groupwise_filr_lookup_password_sync (url, data->user, data->registry, data->source, cancellable);
		if (password && *password)
			filr = e_gw_filr_new (url, data->user, password, &error);
		else
			g_set_error_literal (&error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED, _("Enter the password"));
	}
	if (filr) {
		GUri *uri = g_uri_parse (url, G_URI_FLAGS_NONE, NULL);

		e_gw_filr_set_trusted_certificate (filr, data->certificate);
		info = e_gw_filr_get_info_sync (filr, cancellable, &error);
		if (g_error_matches (error, G_TLS_ERROR, G_TLS_ERROR_BAD_CERTIFICATE))
			data->refused_pem = e_gw_filr_dup_refused_certificate (filr, &data->refused_errors);
		data->host = uri ? g_strdup (g_uri_get_host (uri)) : NULL;
		g_clear_pointer (&uri, g_uri_unref);
	}

	e_gw_filr_free (filr);
	e_util_safe_free_string (password);
	g_free (url);

	if (info)
		g_task_return_pointer (task, info, (GDestroyNotify) e_gw_filr_info_free);
	else
		g_task_return_error (task, error);
}

static void check_clicked_cb (GtkButton *button, FilrTab *tab);

static void
check_done_cb (GObject *source_object,
	       GAsyncResult *result,
	       gpointer user_data)
{
	FilrTab *tab;
	GError *error = NULL;
	FilrChanges *changes = g_task_get_task_data (G_TASK (result));
	EGwFilrInfo *info = g_task_propagate_pointer (G_TASK (result), &error);
	gchar *text;

	/* The tab is gone */
	if (g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
		g_clear_error (&error);
		return;
	}

	tab = user_data;
	g_clear_object (&tab->cancellable);
	gtk_spinner_stop (GTK_SPINNER (tab->spinner));
	gtk_widget_hide (tab->spinner);
	gtk_widget_set_sensitive (tab->check_button, TRUE);

	if (!info && changes->refused_pem) {
		ETrustPromptResponse response;
		gchar *fingerprint;
		GtkWidget *toplevel = gtk_widget_get_toplevel (tab->widget);

		/* Evolution's question, as for the POA */
		response = e_trust_prompt_run_modal (GTK_IS_WINDOW (toplevel) ? GTK_WINDOW (toplevel) : NULL,
			NULL, _("Filr"), changes->host, changes->refused_pem, changes->refused_errors, NULL);
		fingerprint = e_gw_certificate_fingerprint_from_pem (changes->refused_pem);
		if (fingerprint && (response == E_TRUST_PROMPT_RESPONSE_ACCEPT ||
				    response == E_TRUST_PROMPT_RESPONSE_ACCEPT_TEMPORARILY)) {
			g_free (tab->certificate);
			tab->certificate = fingerprint;
			tab->certificate_new = response == E_TRUST_PROMPT_RESPONSE_ACCEPT;
			g_clear_error (&error);
			check_clicked_cb (NULL, tab);
			return;
		}
		g_free (fingerprint);
		text = g_strdup (error->message);
	} else if (!info) {
		text = g_strdup (error->message);
	} else if (e_groupwise_filr_policy_problem (info)) {
		/* TRANSLATORS: %s is what of the server's settings is missing */
		text = g_strdup_printf (_("The login works, but: %s"), e_groupwise_filr_policy_problem (info));
	} else {
		if (info->limit_mb)
			gtk_spin_button_set_value (GTK_SPIN_BUTTON (tab->limit), info->limit_mb);
		text = g_strdup_printf (g_dngettext (GETTEXT_PACKAGE,
			"Connected to Filr %s as %s. Links expire after %u day.",
			"Connected to Filr %s as %s. Links expire after %u days.", info->days_to_expire),
			info->version ? info->version : "", info->user_name ? info->user_name : "?", info->days_to_expire);
	}
	gtk_label_set_text (GTK_LABEL (tab->result), text);
	g_free (text);

	e_gw_filr_info_free (info);
	g_clear_error (&error);
}

static void
check_clicked_cb (GtkButton *button,
		  FilrTab *tab)
{
	GTask *task;

	if (tab->cancellable)
		return;

	gtk_label_set_text (GTK_LABEL (tab->result), "");
	gtk_widget_set_sensitive (tab->check_button, FALSE);
	gtk_widget_show (tab->spinner);
	gtk_spinner_start (GTK_SPINNER (tab->spinner));

	tab->cancellable = g_cancellable_new ();
	task = g_task_new (NULL, tab->cancellable, check_done_cb, tab);
	g_task_set_task_data (task, read_fields (tab), filr_free_changes);
	g_task_run_in_thread (task, check_thread);
	g_object_unref (task);
}

static void
url_changed_cb (GtkEditable *editable,
		FilrTab *tab)
{
	gtk_widget_set_sensitive (tab->check_button,
		!tab->cancellable && *gtk_entry_get_text (GTK_ENTRY (tab->url)));
}

/* ------------------------------------------------------------------ */

static GtkWidget *
add_row (GtkGrid *grid,
	 gint row,
	 const gchar *text,
	 GtkWidget *widget)
{
	GtkWidget *label = gtk_label_new_with_mnemonic (text);

	gtk_label_set_xalign (GTK_LABEL (label), 1.0);
	gtk_label_set_mnemonic_widget (GTK_LABEL (label), widget);
	gtk_grid_attach (grid, label, 0, row, 1, 1);
	gtk_grid_attach (grid, widget, 1, row, 1, 1);

	return widget;
}

static gpointer
filr_new_tab (void)
{
	FilrTab *tab = g_new0 (FilrTab, 1);
	GtkWidget *box, *label, *grid, *row, *limit_row;

	tab->widget = box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
	gtk_container_set_border_width (GTK_CONTAINER (box), 12);

	label = gtk_label_new (_("Large attachments can go to a Filr server; the message then contains links to the files, "
		"which expire. The composer asks before it does so. Without an address this is switched off."));
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 70);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);

	grid = gtk_grid_new ();
	gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
	gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
	gtk_box_pack_start (GTK_BOX (box), grid, FALSE, FALSE, 0);

	tab->url = add_row (GTK_GRID (grid), 0, _("Filr _server:"), gtk_entry_new ());
	gtk_entry_set_placeholder_text (GTK_ENTRY (tab->url), "https://filr.example.com");
	gtk_widget_set_hexpand (tab->url, TRUE);
	tab->user = add_row (GTK_GRID (grid), 1, _("_User name:"), gtk_entry_new ());
	tab->password = add_row (GTK_GRID (grid), 2, _("_Password:"), gtk_entry_new ());
	gtk_entry_set_visibility (GTK_ENTRY (tab->password), FALSE);
	gtk_entry_set_input_purpose (GTK_ENTRY (tab->password), GTK_INPUT_PURPOSE_PASSWORD);
	gtk_entry_set_placeholder_text (GTK_ENTRY (tab->password), _("empty: as in the keyring, or that of the GroupWise account"));

	limit_row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
	tab->limit = gtk_spin_button_new_with_range (1, CAMEL_GROUPWISE_FILR_LIMIT_MAX, 1);
	gtk_box_pack_start (GTK_BOX (limit_row), tab->limit, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (limit_row), gtk_label_new (_("MB")), FALSE, FALSE, 0);
	add_row (GTK_GRID (grid), 3, _("_Ask when attachments are larger than:"), limit_row);

	row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
	tab->check_button = gtk_button_new_with_mnemonic (_("C_heck the Connection"));
	gtk_widget_set_valign (tab->check_button, GTK_ALIGN_START);
	gtk_widget_set_sensitive (tab->check_button, FALSE);
	gtk_box_pack_start (GTK_BOX (row), tab->check_button, FALSE, FALSE, 0);
	tab->spinner = gtk_spinner_new ();
	gtk_widget_set_no_show_all (tab->spinner, TRUE);
	gtk_widget_set_valign (tab->spinner, GTK_ALIGN_START);
	gtk_box_pack_start (GTK_BOX (row), tab->spinner, FALSE, FALSE, 0);
	tab->result = gtk_label_new (NULL);
	gtk_label_set_line_wrap (GTK_LABEL (tab->result), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (tab->result), 55);
	gtk_label_set_xalign (GTK_LABEL (tab->result), 0.0);
	gtk_label_set_selectable (GTK_LABEL (tab->result), TRUE);
	gtk_widget_set_can_focus (tab->result, FALSE);
	gtk_box_pack_start (GTK_BOX (row), tab->result, TRUE, TRUE, 0);
	gtk_box_pack_start (GTK_BOX (box), row, FALSE, FALSE, 0);

	g_signal_connect (tab->check_button, "clicked", G_CALLBACK (check_clicked_cb), tab);
	g_signal_connect (tab->url, "changed", G_CALLBACK (url_changed_cb), tab);

	return tab;
}

static void
filr_set_account (gpointer tab_ptr,
		  ESourceRegistry *registry,
		  ESource *account_source)
{
	FilrTab *tab = tab_ptr;
	CamelGroupwiseSettings *settings = e_gw_backend_ref_settings (registry, account_source);

	tab->registry = g_object_ref (registry);
	tab->source = g_object_ref (account_source);
	tab->old_limit = CAMEL_GROUPWISE_FILR_LIMIT_DEFAULT;
	if (settings) {
		tab->default_user = camel_network_settings_dup_user (CAMEL_NETWORK_SETTINGS (settings));
		tab->old_url = camel_groupwise_settings_dup_filr_url (settings);
		tab->old_user = camel_groupwise_settings_dup_filr_user (settings);
		tab->old_limit = camel_groupwise_settings_get_filr_limit (settings);
		tab->certificate = camel_groupwise_settings_dup_filr_certificate (settings);
		g_object_unref (settings);
	}
	gtk_entry_set_text (GTK_ENTRY (tab->url), tab->old_url ? tab->old_url : "");
	gtk_entry_set_text (GTK_ENTRY (tab->user), tab->old_user ? tab->old_user : "");
	if (tab->default_user)
		gtk_entry_set_placeholder_text (GTK_ENTRY (tab->user), tab->default_user);
	gtk_spin_button_set_value (GTK_SPIN_BUTTON (tab->limit), tab->old_limit);
}

static GtkWidget *
filr_get_widget (gpointer tab)
{
	return ((FilrTab *) tab)->widget;
}

/* Nothing of it is a setting the GroupWise server keeps */
static gpointer
filr_load_sync (EGwConnection *cnc,
		GCancellable *cancellable,
		GError **error)
{
	return NULL;
}

static void
filr_fill (gpointer tab,
	   gpointer data)
{
}

static gpointer
filr_collect (gpointer tab_ptr)
{
	FilrTab *tab = tab_ptr;
	FilrChanges *changes = read_fields (tab);
	gchar *user = g_strstrip (g_strdup (gtk_entry_get_text (GTK_ENTRY (tab->user))));
	gboolean changed;

	changed = changes->password || changes->limit != tab->old_limit || changes->certificate_new ||
		g_strcmp0 (changes->url, tab->old_url ? tab->old_url : "") != 0 ||
		g_strcmp0 (user, tab->old_user ? tab->old_user : "") != 0;
	g_free (user);
	if (!changed || !changes->source) {
		filr_free_changes (changes);
		return NULL;
	}

	return changes;
}

static gboolean
filr_apply_sync (gpointer ptr,
		 EGwConnection *cnc,
		 GCancellable *cancellable,
		 GError **error)
{
	FilrChanges *changes = ptr;
	const gchar *extension_name;
	CamelGroupwiseSettings *settings;
	ESource *source;
	gchar *url = NULL;
	gboolean success;

	if (*changes->url) {
		url = e_gw_filr_normalize_url (changes->url, error);
		if (!url)
			return FALSE;
	}

	if (url && changes->password &&
	    !e_groupwise_filr_store_password_sync (url, changes->user, changes->password, TRUE, cancellable, error)) {
		g_free (url);
		return FALSE;
	}

	e_gw_backend_ensure_types ();
	extension_name = e_source_camel_get_extension_name ("groupwise");
	source = e_source_registry_find_extension (changes->registry, changes->source, extension_name);
	if (!source) {
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, _("The account has no GroupWise settings"));
		g_free (url);
		return FALSE;
	}
	settings = CAMEL_GROUPWISE_SETTINGS (e_source_camel_get_settings (e_source_get_extension (source, extension_name)));
	camel_groupwise_settings_set_filr_url (settings, url);
	camel_groupwise_settings_set_filr_user (settings, changes->user);
	camel_groupwise_settings_set_filr_limit (settings, changes->limit);
	if (changes->certificate_new)
		camel_groupwise_settings_set_filr_certificate (settings, changes->certificate);
	success = e_source_write_sync (source, cancellable, error);

	g_object_unref (source);
	g_free (url);

	return success;
}

static void
filr_free_nothing (gpointer data)
{
}

static void
filr_free_tab (gpointer tab_ptr)
{
	FilrTab *tab = tab_ptr;

	/* A check still running finds the tab gone: its callback must not use it */
	if (tab->cancellable) {
		g_cancellable_cancel (tab->cancellable);
		g_object_unref (tab->cancellable);
	}
	g_clear_object (&tab->registry);
	g_clear_object (&tab->source);
	g_free (tab->default_user);
	g_free (tab->old_url);
	g_free (tab->old_user);
	g_free (tab->certificate);
	g_free (tab);
}

const EGroupwiseSettingsTab *
e_groupwise_filr_tab (void)
{
	static const EGroupwiseSettingsTab tab = {
		N_("Filr"),
		filr_new_tab,
		filr_get_widget,
		filr_load_sync,
		filr_fill,
		filr_collect,
		filr_apply_sync,
		filr_free_nothing,
		filr_free_changes,
		filr_free_tab,
		filr_set_account
	};

	return &tab;
}
