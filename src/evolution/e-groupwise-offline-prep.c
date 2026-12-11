/*
 * e-groupwise-offline-prep.c: prepare a GroupWise account for work offline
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
 * What the "Hit the Road" of the GroupWise client does: before going
 * offline, everything is fetched that is needed without the server.
 *
 * Calendars and address books are kept whole in the local caches of their
 * backends already; a refresh brings them up to date, also those not
 * opened in this session. The refresh of a meta backend returns at once;
 * its end shows in the views as a progress without a message, so a view
 * that matches nothing is open while it runs.
 * Messages are only in the cache once opened: those of the last days are
 * downloaded, from all mail folders (not the Trash, the Junk Mail, the
 * search result folders) or from the Mailbox and the Cabinet only.
 * Proxy accounts and proxy calendars are left out.
 */

#include "gw-camel-compat.h"

#include <glib/gi18n-lib.h>

#include <libebook/libebook.h>
#include <libecal/libecal.h>
#include <e-util/e-util.h>
#include <shell/e-shell-backend.h>
#include <shell/e-shell-view.h>
#include <shell/e-shell-window.h>

#include "e-gw-addressbook.h"
#include "e-gw-backend-utils.h"
#include "e-gw-folder.h"
#include "e-source-groupwise-folder.h"
#include "e-groupwise-offline-prep.h"
#include "e-groupwise-ui-utils.h"

#define DEFAULT_DAYS 30
/* A refresh that has not begun by then is not coming */
#define START_TIMEOUT_SECONDS 60
#define REFRESH_TIMEOUT_SECONDS (30 * 60)

typedef struct {
	EShellView *shell_view;
	ESourceRegistry *registry;
	ESource *account;
	ESource *collection;
	CamelStore *store;
	EActivity *activity;

	gboolean mail;
	guint days;
	gboolean all_folders;
	gboolean calendars;
	gboolean books;
	gboolean system_book;

	/* the results */
	gboolean unreachable;
	guint folders;
	guint fetched;
	guint present;
	guint calendars_done;
	guint books_done;
	GString *problems;
} Prep;

static void
prep_free (Prep *prep)
{
	g_clear_object (&prep->shell_view);
	g_clear_object (&prep->registry);
	g_clear_object (&prep->account);
	g_clear_object (&prep->collection);
	g_clear_object (&prep->store);
	g_clear_object (&prep->activity);
	g_string_free (prep->problems, TRUE);
	g_free (prep);
}

static void
add_problem (Prep *prep,
	     const gchar *what,
	     const GError *error)
{
	g_string_append_printf (prep->problems, "\n• %s: %s", what, error ? error->message : _("Unknown error"));
}

/* The source the options of the account live on: the collection */
static ESource *
ref_collection (ESourceRegistry *registry,
		ESource *account)
{
	const gchar *extension_name;
	ESource *source = g_object_ref (account);
	guint depth;

	e_gw_backend_ensure_types ();
	extension_name = e_source_camel_get_extension_name ("groupwise");
	for (depth = 0; source && depth < 4; depth++) {
		const gchar *parent = e_source_get_parent (source);
		ESource *next;

		if (e_source_has_extension (source, extension_name))
			return source;
		next = parent && *parent ? e_source_registry_ref_source (registry, parent) : NULL;
		g_object_unref (source);
		source = next;
	}
	g_clear_object (&source);

	return NULL;
}

static CamelOfflineSettings *
get_offline_settings (ESource *collection)
{
	return CAMEL_OFFLINE_SETTINGS (e_source_camel_get_settings (
		e_source_get_extension (collection, e_source_camel_get_extension_name ("groupwise"))));
}

/* ------------------------------------------------------------------ */
/* Mail */

/* Whether the folder (its GroupWise folder) holds mail worth taking along */
static gboolean
wanted_folder (GHashTable *by_id,
	       const EGwFolder *folder,
	       gboolean all_folders)
{
	const EGwFolder *up;
	guint depth;

	switch (folder->type) {
	case E_GW_FOLDER_TYPE_ROOT:
	case E_GW_FOLDER_TYPE_TRASH:
	case E_GW_FOLDER_TYPE_JUNK:
	case E_GW_FOLDER_TYPE_QUERY:
	case E_GW_FOLDER_TYPE_CALENDAR:
	case E_GW_FOLDER_TYPE_CONTACTS:
	case E_GW_FOLDER_TYPE_CHECKLIST:
	case E_GW_FOLDER_TYPE_DOCUMENTS:
	case E_GW_FOLDER_TYPE_NOTES:
		return FALSE;
	case E_GW_FOLDER_TYPE_MAILBOX:
	case E_GW_FOLDER_TYPE_CABINET:
		return TRUE;
	default:
		break;
	}

	if (all_folders)
		return TRUE;

	/* Otherwise only what is in the Cabinet */
	for (up = folder, depth = 0; up && up->parent_id && depth < 64; depth++) {
		up = g_hash_table_lookup (by_id, up->parent_id);
		if (up && up->type == E_GW_FOLDER_TYPE_CABINET)
			return TRUE;
	}

	return FALSE;
}

static void
collect_full_names (CamelFolderInfo *info,
		    GPtrArray *full_names)
{
	for (; info; info = info->next) {
		if (!(info->flags & CAMEL_FOLDER_NOSELECT))
			g_ptr_array_add (full_names, g_strdup (info->full_name));
		collect_full_names (info->child, full_names);
	}
}

/* The messages of the last days of one folder that are not here yet */
static void
download_folder (Prep *prep,
		 const gchar *full_name,
		 gint64 since,
		 GCancellable *cancellable)
{
	CamelFolder *folder;
	GPtrArray *uids, *recent, *uncached;
	GError *error = NULL;
	guint ii;

	folder = camel_store_get_folder_sync (prep->store, full_name, 0, cancellable, &error);
	if (!folder) {
		if (!g_cancellable_is_cancelled (cancellable))
			add_problem (prep, full_name, error);
		g_clear_error (&error);
		return;
	}

	camel_operation_push_message (cancellable, _("Downloading messages of “%s”"),
		camel_folder_get_display_name (folder));

	if (!camel_folder_refresh_info_sync (folder, cancellable, &error)) {
		/* What the folder has already is still worth taking */
		g_clear_error (&error);
	}

	uids = camel_folder_get_uids (folder);
	recent = g_ptr_array_new ();
	for (ii = 0; uids && ii < uids->len; ii++) {
		CamelMessageInfo *info = camel_folder_get_message_info (folder, uids->pdata[ii]);
		gint64 date;

		if (!info)
			continue;
		date = camel_message_info_get_date_received (info);
		if (date <= 0)
			date = camel_message_info_get_date_sent (info);
		if (date >= since)
			g_ptr_array_add (recent, uids->pdata[ii]);
		g_object_unref (info);
	}

	uncached = recent->len ? camel_folder_get_uncached_uids (folder, recent, NULL) : NULL;
	prep->present += recent->len - (uncached ? uncached->len : 0);
	for (ii = 0; uncached && ii < uncached->len && !g_cancellable_is_cancelled (cancellable); ii++) {
		camel_operation_progress (cancellable, ii * 100 / uncached->len);
		if (camel_folder_synchronize_message_sync (folder, uncached->pdata[ii], cancellable, &error)) {
			prep->fetched++;
		} else if (!g_cancellable_is_cancelled (cancellable)) {
			/* One message that does not come keeps none of the others */
			g_debug ("offline preparation: message %s of %s: %s", (const gchar *) uncached->pdata[ii],
				full_name, error ? error->message : "?");
		}
		g_clear_error (&error);
	}
	prep->folders++;

	if (uncached)
		camel_folder_free_uids (folder, uncached);
	g_ptr_array_unref (recent);
	if (uids)
		camel_folder_free_uids (folder, uids);
	camel_operation_pop_message (cancellable);
	g_object_unref (folder);
}

static gboolean
prepare_mail (Prep *prep,
	      GCancellable *cancellable)
{
	EGwConnection *cnc;
	GPtrArray *folders, *full_names;
	GHashTable *ids, *by_id;
	CamelFolderInfo *info;
	GError *error = NULL;
	gint64 since;
	guint ii;

	camel_operation_push_message (cancellable, _("Connecting to the GroupWise server"));
	cnc = e_groupwise_ui_connect_items_sync (prep->registry, prep->account, cancellable, &error);
	camel_operation_pop_message (cancellable);
	if (!cnc) {
		prep->unreachable = TRUE;
		if (!g_cancellable_is_cancelled (cancellable))
			add_problem (prep, _("GroupWise server"), error);
		g_clear_error (&error);
		return FALSE;
	}

	folders = e_gw_connection_get_folder_list_sync (cnc, NULL, TRUE, cancellable, &error);
	g_object_unref (cnc);
	if (!folders) {
		if (!g_cancellable_is_cancelled (cancellable))
			add_problem (prep, _("Folder list"), error);
		g_clear_error (&error);
		return TRUE;
	}

	if (!prep->mail) {
		g_ptr_array_unref (folders);
		return TRUE;
	}

	ids = e_groupwise_ui_folder_ids (folders);
	by_id = g_hash_table_new (g_str_hash, g_str_equal);
	for (ii = 0; ii < folders->len; ii++) {
		EGwFolder *folder = folders->pdata[ii];

		if (folder->id)
			g_hash_table_insert (by_id, folder->id, folder);
	}

	full_names = g_ptr_array_new_with_free_func (g_free);
	info = camel_store_get_folder_info_sync (prep->store, NULL, CAMEL_STORE_FOLDER_INFO_RECURSIVE, cancellable, &error);
	if (info) {
		collect_full_names (info, full_names);
		camel_folder_info_free (info);
	} else if (!g_cancellable_is_cancelled (cancellable)) {
		add_problem (prep, _("Folder list"), error);
	}
	g_clear_error (&error);

	since = g_get_real_time () / G_USEC_PER_SEC - (gint64) prep->days * 24 * 60 * 60;
	for (ii = 0; ii < full_names->len && !g_cancellable_is_cancelled (cancellable); ii++) {
		const gchar *id = g_hash_table_lookup (ids, full_names->pdata[ii]);
		const EGwFolder *folder = id ? g_hash_table_lookup (by_id, id) : NULL;

		if (folder && wanted_folder (by_id, folder, prep->all_folders))
			download_folder (prep, full_names->pdata[ii], since, cancellable);
	}

	g_ptr_array_unref (full_names);
	g_hash_table_unref (by_id);
	g_hash_table_unref (ids);
	g_ptr_array_unref (folders);

	return TRUE;
}

/* ------------------------------------------------------------------ */
/* Calendars and address books */

typedef struct {
	gboolean complete;
	gboolean requested;
	gboolean started;
	gboolean finished;
} RefreshState;

static void
view_complete_cb (GObject *view,
		  const GError *error,
		  RefreshState *state)
{
	state->complete = TRUE;
}

static void
view_progress_cb (GObject *view,
		  guint percent,
		  const gchar *message,
		  RefreshState *state)
{
	if (!state->requested)
		return;
	if (message && *message)
		state->started = TRUE;
	else
		state->finished = TRUE;
}

static gboolean
wake_up_cb (gpointer user_data)
{
	return G_SOURCE_CONTINUE;
}

/* Runs @context until @flag is set, the time is over or the work cancelled */
static void
wait_for (GMainContext *context,
	  gboolean *flag,
	  gint seconds,
	  GCancellable *cancellable)
{
	gint64 deadline = g_get_monotonic_time () + (gint64) seconds * G_USEC_PER_SEC;
	GSource *timer = g_timeout_source_new (250);

	g_source_set_callback (timer, wake_up_cb, NULL, NULL);
	g_source_attach (timer, context);
	while (!*flag && !g_cancellable_is_cancelled (cancellable) && g_get_monotonic_time () < deadline)
		g_main_context_iteration (context, TRUE);
	g_source_destroy (timer);
	g_source_unref (timer);
}

/* A refresh of the source's backend, waited for; FALSE with @error when it
 * could not be done */
static gboolean
refresh_source (ESource *source,
		GCancellable *cancellable,
		GError **error)
{
	GMainContext *context = g_main_context_new ();
	RefreshState state = { FALSE, FALSE, FALSE, FALSE };
	EClient *client = NULL;
	GObject *view = NULL;
	gboolean success = FALSE;

	g_main_context_push_thread_default (context);

	if (e_source_has_extension (source, E_SOURCE_EXTENSION_ADDRESS_BOOK)) {
		client = e_book_client_connect_sync (source, 30, cancellable, error);
		if (client) {
			EBookClientView *book_view = NULL;

			if (e_book_client_get_view_sync (E_BOOK_CLIENT (client), "#f", &book_view, cancellable, error))
				view = G_OBJECT (book_view);
		}
	} else {
		ECalClientSourceType type = E_CAL_CLIENT_SOURCE_TYPE_EVENTS;

		if (e_source_has_extension (source, E_SOURCE_EXTENSION_TASK_LIST))
			type = E_CAL_CLIENT_SOURCE_TYPE_TASKS;
		else if (e_source_has_extension (source, E_SOURCE_EXTENSION_MEMO_LIST))
			type = E_CAL_CLIENT_SOURCE_TYPE_MEMOS;
		client = e_cal_client_connect_sync (source, type, 30, cancellable, error);
		if (client) {
			ECalClientView *cal_view = NULL;

			if (e_cal_client_get_view_sync (E_CAL_CLIENT (client), "#f", &cal_view, cancellable, error))
				view = G_OBJECT (cal_view);
		}
	}

	if (view) {
		g_signal_connect (view, "complete", G_CALLBACK (view_complete_cb), &state);
		g_signal_connect (view, "progress", G_CALLBACK (view_progress_cb), &state);
		if (E_IS_BOOK_CLIENT_VIEW (view))
			e_book_client_view_start (E_BOOK_CLIENT_VIEW (view), error);
		else
			e_cal_client_view_start (E_CAL_CLIENT_VIEW (view), error);
		wait_for (context, &state.complete, 30, cancellable);

		state.requested = TRUE;
		if (e_client_refresh_sync (client, cancellable, error)) {
			success = TRUE;
			wait_for (context, &state.started, START_TIMEOUT_SECONDS, cancellable);
			if (state.started)
				wait_for (context, &state.finished, REFRESH_TIMEOUT_SECONDS, cancellable);
		}

		g_signal_handlers_disconnect_by_data (view, &state);
		if (E_IS_BOOK_CLIENT_VIEW (view))
			e_book_client_view_stop (E_BOOK_CLIENT_VIEW (view), NULL);
		else
			e_cal_client_view_stop (E_CAL_CLIENT_VIEW (view), NULL);
		g_object_unref (view);
	}
	g_clear_object (&client);

	/* What is left of the clients' work goes with the context */
	while (g_main_context_iteration (context, FALSE))
		;
	g_main_context_pop_thread_default (context);
	g_main_context_unref (context);

	return success && !g_cancellable_is_cancelled (cancellable);
}

static void
prepare_sources (Prep *prep,
		 GCancellable *cancellable)
{
	GList *sources, *link;
	const gchar *collection_uid = e_source_get_uid (prep->collection);

	sources = e_source_registry_list_sources (prep->registry, NULL);
	for (link = sources; link && !g_cancellable_is_cancelled (cancellable); link = g_list_next (link)) {
		ESource *source = link->data;
		ESourceGroupwiseFolder *extension;
		gboolean is_book = e_source_has_extension (source, E_SOURCE_EXTENSION_ADDRESS_BOOK);
		gboolean is_calendar = e_source_has_extension (source, E_SOURCE_EXTENSION_CALENDAR) ||
			e_source_has_extension (source, E_SOURCE_EXTENSION_TASK_LIST) ||
			e_source_has_extension (source, E_SOURCE_EXTENSION_MEMO_LIST);
		gchar *role, *id;
		gboolean wanted;
		GError *error = NULL;

		if (g_strcmp0 (e_source_get_parent (source), collection_uid) != 0 || !e_source_get_enabled (source) ||
		    !e_source_has_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER))
			continue;

		extension = e_source_get_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER);
		role = e_source_groupwise_folder_dup_role (extension);
		id = e_source_groupwise_folder_dup_id (extension);
		wanted = g_strcmp0 (role, E_GW_SOURCE_ROLE_PROXY) != 0 &&
			((is_calendar && prep->calendars) ||
			 (is_book && prep->books && (prep->system_book || g_strcmp0 (id, E_GW_SYSTEM_ADDRESS_BOOK_ID) != 0)));
		g_free (role);
		g_free (id);
		if (!wanted)
			continue;

		camel_operation_push_message (cancellable, _("Synchronizing “%s”"), e_source_get_display_name (source));
		if (refresh_source (source, cancellable, &error)) {
			if (is_book)
				prep->books_done++;
			else
				prep->calendars_done++;
		} else if (!g_cancellable_is_cancelled (cancellable)) {
			add_problem (prep, e_source_get_display_name (source), error);
		}
		g_clear_error (&error);
		camel_operation_pop_message (cancellable);
	}
	g_list_free_full (sources, g_object_unref);
}

/* ------------------------------------------------------------------ */

static void
prepare_thread (GTask *task,
		gpointer source_object,
		gpointer task_data,
		GCancellable *cancellable)
{
	Prep *prep = task_data;

	/* Without the server there is nothing to fetch */
	if (prepare_mail (prep, cancellable) && (prep->calendars || prep->books))
		prepare_sources (prep, cancellable);

	g_task_return_boolean (task, TRUE);
}

static void
prepare_done_cb (GObject *source_object,
		 GAsyncResult *result,
		 gpointer user_data)
{
	Prep *prep = g_task_get_task_data (G_TASK (result));
	GCancellable *cancellable = g_task_get_cancellable (G_TASK (result));
	GtkWidget *dialog;
	GString *text;

	if (g_cancellable_is_cancelled (cancellable)) {
		e_activity_set_state (prep->activity, E_ACTIVITY_CANCELLED);
		return;
	}
	e_activity_set_state (prep->activity, E_ACTIVITY_COMPLETED);

	text = g_string_new ("");
	if (prep->mail && !prep->unreachable) {
		/* Translators: the first part of the summary of the offline
		 * preparation; %u is a number of messages */
		g_string_append_printf (text, g_dngettext (GETTEXT_PACKAGE, "%u message downloaded", "%u messages downloaded", prep->fetched),
			prep->fetched);
		g_string_append (text, " ");
		/* Translators: continues "%u messages downloaded"; the first %u
		 * is a number of messages, the second of folders */
		g_string_append_printf (text, g_dngettext (GETTEXT_PACKAGE, "(%u was here already) from %u folder.",
			"(%u were here already) from %u folders.", prep->folders), prep->present, prep->folders);
	}
	if (prep->calendars) {
		if (text->len)
			g_string_append_c (text, '\n');
		g_string_append_printf (text, g_dngettext (GETTEXT_PACKAGE, "%u calendar, task or memo list synchronized.",
			"%u calendars, task and memo lists synchronized.", prep->calendars_done), prep->calendars_done);
	}
	if (prep->books) {
		if (text->len)
			g_string_append_c (text, '\n');
		g_string_append_printf (text, g_dngettext (GETTEXT_PACKAGE, "%u address book synchronized.",
			"%u address books synchronized.", prep->books_done), prep->books_done);
	}
	if (prep->problems->len) {
		if (text->len)
			g_string_append (text, "\n\n");
		g_string_append (text, _("Not everything could be fetched:"));
		g_string_append (text, prep->problems->str);
	}

	dialog = gtk_message_dialog_new (GTK_WINDOW (e_shell_view_get_shell_window (prep->shell_view)),
		GTK_DIALOG_DESTROY_WITH_PARENT,
		prep->unreachable ? GTK_MESSAGE_ERROR : prep->problems->len ? GTK_MESSAGE_WARNING : GTK_MESSAGE_INFO,
		GTK_BUTTONS_CLOSE, "%s",
		prep->unreachable ? _("The GroupWise server cannot be reached") : _("Ready for the road"));
	gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (dialog), "%s", text->str);
	gtk_window_set_title (GTK_WINDOW (dialog), _("Prepare for Offline Work"));
	g_signal_connect (dialog, "response", G_CALLBACK (gtk_widget_destroy), NULL);
	gtk_widget_show (dialog);
	g_string_free (text, TRUE);
}

static void
start (Prep *prep)
{
	EShellBackend *shell_backend = e_shell_view_get_shell_backend (prep->shell_view);
	GCancellable *cancellable = camel_operation_new ();
	GTask *task;

	prep->activity = e_activity_new ();
	e_activity_set_text (prep->activity, _("Preparing for offline work"));
	e_activity_set_cancellable (prep->activity, cancellable);
	e_activity_set_alert_sink (prep->activity, E_ALERT_SINK (e_shell_view_get_shell_content (prep->shell_view)));
	e_shell_backend_add_activity (shell_backend, prep->activity);

	task = g_task_new (NULL, cancellable, prepare_done_cb, NULL);
	g_task_set_task_data (task, prep, (GDestroyNotify) prep_free);
	g_task_run_in_thread (task, prepare_thread);
	g_object_unref (task);
	g_object_unref (cancellable);
}

/* From now on the account keeps the messages of the last days itself (the
 * account option "Copy folder content locally for offline operation") */
static void
set_stay_synchronized (ESource *collection,
		       gboolean stay,
		       guint days)
{
	ESourceOffline *offline = e_source_get_extension (collection, E_SOURCE_EXTENSION_OFFLINE);
	CamelOfflineSettings *settings = get_offline_settings (collection);
	GError *error = NULL;

	e_source_offline_set_stay_synchronized (offline, stay);
	if (stay) {
		camel_offline_settings_set_limit_by_age (settings, TRUE);
		camel_offline_settings_set_limit_unit (settings, CAMEL_TIME_UNIT_DAYS);
		camel_offline_settings_set_limit_value (settings, (gint) days);
	}
	if (!e_source_write_sync (collection, NULL, &error)) {
		g_warning ("offline preparation: account options not saved: %s", error->message);
		g_clear_error (&error);
	}
}

/* ------------------------------------------------------------------ */
/* The dialog */

static GtkWidget *
add_check (GtkGrid *grid,
	   gint row,
	   gint indent,
	   const gchar *label,
	   gboolean active)
{
	GtkWidget *widget = gtk_check_button_new_with_mnemonic (label);

	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (widget), active);
	gtk_widget_set_margin_start (widget, indent * 24);
	gtk_grid_attach (grid, widget, 0, row, 3, 1);

	return widget;
}

static void
add_hint (GtkGrid *grid,
	  gint row,
	  gint indent,
	  const gchar *text)
{
	GtkWidget *widget = gtk_label_new (text);

	gtk_label_set_line_wrap (GTK_LABEL (widget), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (widget), 60);
	gtk_label_set_xalign (GTK_LABEL (widget), 0.0);
	gtk_widget_set_margin_start (widget, indent * 24);
	gtk_style_context_add_class (gtk_widget_get_style_context (widget), "dim-label");
	gtk_grid_attach (grid, widget, 0, row, 3, 1);
}

void
e_groupwise_offline_prep_show (EShellView *shell_view,
			       CamelStore *store,
			       ESource *account)
{
	ESourceRegistry *registry = e_shell_get_registry (e_shell_backend_get_shell (e_shell_view_get_shell_backend (shell_view)));
	ESource *collection = ref_collection (registry, account);
	CamelOfflineSettings *settings;
	GtkWidget *dialog, *content, *grid, *widget, *box;
	GtkWidget *mail, *days, *all_folders, *calendars, *books, *system_book, *stay;
	gboolean was_staying;
	guint initial_days = DEFAULT_DAYS;
	gint row = 0;

	if (!collection)
		return;

	settings = get_offline_settings (collection);
	was_staying = e_source_offline_get_stay_synchronized (e_source_get_extension (collection, E_SOURCE_EXTENSION_OFFLINE));
	if (was_staying && camel_offline_settings_get_limit_by_age (settings) &&
	    camel_offline_settings_get_limit_unit (settings) == CAMEL_TIME_UNIT_DAYS &&
	    camel_offline_settings_get_limit_value (settings) > 0)
		initial_days = camel_offline_settings_get_limit_value (settings);

	dialog = gtk_dialog_new_with_buttons (_("Prepare for Offline Work"),
		GTK_WINDOW (e_shell_view_get_shell_window (shell_view)),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		_("_Prepare"), GTK_RESPONSE_OK,
		NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));

	grid = gtk_grid_new ();
	gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
	gtk_grid_set_column_spacing (GTK_GRID (grid), 6);
	gtk_container_set_border_width (GTK_CONTAINER (grid), 12);
	gtk_box_pack_start (GTK_BOX (content), grid, TRUE, TRUE, 0);

	widget = gtk_label_new (_("Everything needed without a connection to the server is fetched now, in the "
		"background. When it is done, Evolution can go offline."));
	gtk_label_set_line_wrap (GTK_LABEL (widget), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (widget), 60);
	gtk_label_set_xalign (GTK_LABEL (widget), 0.0);
	gtk_widget_set_margin_bottom (widget, 6);
	gtk_grid_attach (GTK_GRID (grid), widget, 0, row++, 3, 1);

	box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
	mail = gtk_check_button_new_with_mnemonic (_("Download the _messages of the last"));
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (mail), TRUE);
	days = gtk_spin_button_new_with_range (1, 3650, 1);
	gtk_spin_button_set_value (GTK_SPIN_BUTTON (days), initial_days);
	gtk_box_pack_start (GTK_BOX (box), mail, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (box), days, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (box), gtk_label_new (C_("offline", "days")), FALSE, FALSE, 0);
	gtk_grid_attach (GTK_GRID (grid), box, 0, row++, 3, 1);

	all_folders = gtk_radio_button_new_with_mnemonic (NULL, _("from _all mail folders"));
	gtk_widget_set_margin_start (all_folders, 24);
	gtk_grid_attach (GTK_GRID (grid), all_folders, 0, row++, 3, 1);
	widget = gtk_radio_button_new_with_mnemonic_from_widget (GTK_RADIO_BUTTON (all_folders),
		_("from the Mailbox and the _Cabinet only"));
	gtk_widget_set_margin_start (widget, 24);
	gtk_grid_attach (GTK_GRID (grid), widget, 0, row++, 3, 1);
	add_hint (GTK_GRID (grid), row++, 1,
		_("The Trash, the Junk Mail and the search result folders are left out."));
	e_binding_bind_property (mail, "active", days, "sensitive", G_BINDING_SYNC_CREATE);
	e_binding_bind_property (mail, "active", all_folders, "sensitive", G_BINDING_SYNC_CREATE);
	e_binding_bind_property (mail, "active", widget, "sensitive", G_BINDING_SYNC_CREATE);

	calendars = add_check (GTK_GRID (grid), row++, 0, _("Synchronize the ca_lendars, task and memo lists"), TRUE);
	books = add_check (GTK_GRID (grid), row++, 0, _("Synchronize the address _books"), TRUE);
	system_book = add_check (GTK_GRID (grid), row++, 1,
		_("also the _GroupWise Address Book of the system (it can be large)"), FALSE);
	e_binding_bind_property (books, "active", system_book, "sensitive", G_BINDING_SYNC_CREATE);
	add_hint (GTK_GRID (grid), row++, 0,
		_("Proxy accounts and the calendars of other users opened by proxy are not synchronized."));

	stay = add_check (GTK_GRID (grid), row++, 0, _("_Keep it up to date from now on"), was_staying);
	gtk_widget_set_margin_top (stay, 6);
	add_hint (GTK_GRID (grid), row++, 1,
		_("Switches on the account option “Copy folder content locally for offline operation” for the "
		  "messages of the same number of days: Evolution then downloads new messages by itself."));

	gtk_widget_show_all (dialog);

	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		Prep *prep = g_new0 (Prep, 1);
		gboolean staying = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (stay));

		prep->shell_view = g_object_ref (shell_view);
		prep->registry = g_object_ref (registry);
		prep->account = g_object_ref (account);
		prep->collection = g_object_ref (collection);
		prep->store = g_object_ref (store);
		prep->mail = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (mail));
		prep->days = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (days));
		prep->all_folders = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (all_folders));
		prep->calendars = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (calendars));
		prep->books = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (books));
		prep->system_book = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (system_book));
		prep->problems = g_string_new ("");

		if (staying != was_staying || (staying && prep->days != initial_days))
			set_stay_synchronized (collection, staying, prep->days);

		start (prep);
	}

	gtk_widget_destroy (dialog);
	g_object_unref (collection);
}
