/*
 * e-groupwise-mail-ui.c: GroupWise actions in Evolution's mail view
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
 * "Restore" in the Trash of a GroupWise account: the messages go back where
 * they were deleted from, as "Undelete" in the GroupWise clients. Evolution's
 * own "Undelete" only clears a deletion mark, which GroupWise Trash items do
 * not have. The action flags the messages (CAMEL_GROUPWISE_RESTORE_FLAG of
 * the provider) and synchronizes the folder, the provider does the rest.
 */

#include "gw-camel-compat.h"
#include <string.h>

#include <glib/gi18n-lib.h>

#include <e-util/e-util.h>
#include <libemail-engine/libemail-engine.h>
#include <mail/e-mail-backend.h>
#include <mail/e-mail-reader.h>
#include <calendar/gui/e-calendar-view.h>
#include <mail/em-folder-tree.h>
#include <mail/message-list.h>
#include <shell/e-shell-sidebar.h>
#include <shell/e-shell-window.h>
#include <shell/e-shell-view.h>

#include "e-gw-junk.h"
#include "e-source-groupwise-folder.h"
#include "e-groupwise-calendar-events.h"
#include "e-groupwise-defaults.h"
#include "e-groupwise-delete-dialog.h"
#include "e-groupwise-events-port.h"
#include "e-groupwise-invitation.h"
#include "e-groupwise-offline-prep.h"
#include "e-groupwise-phone-message.h"
#include "e-groupwise-proxy-calendar.h"
#include "e-groupwise-proxy-options.h"
#include "e-groupwise-sent-items.h"
#include "e-groupwise-share-accept.h"
#include "e-groupwise-share-tab.h"

#include "e-groupwise-filr.h"
#include "e-groupwise-mail-ui.h"
#include "e-groupwise-settings-window.h"
#include "e-groupwise-rule-runner.h"
#include "e-groupwise-signature-sync.h"
#include "e-groupwise-ui-utils.h"

/* As in camel-groupwise-folder.h */
#define RESTORE_FLAG "gw-restore"
#define RESTORE_ACTION "groupwise-mail-restore"
#define SETTINGS_ACTION "groupwise-account-settings"
#define SHARE_ACTION "groupwise-folder-share"
#define OFFLINE_PREP_ACTION "groupwise-offline-prep"
#define ACCEPT_SHARE_ACTION "groupwise-share-accept"
#define PHONE_MESSAGE_ACTION "new-menu-groupwise-phone-message"
#define CALENDAR_SHARE_ACTION "groupwise-calendar-share"
#define BOOK_SHARE_ACTION "groupwise-book-share"
#define CALENDAR_RENAME_ACTION "groupwise-calendar-rename"
#define EVENT_DELEGATE_ACTION "groupwise-event-delegate"
#define CALENDAR_PROXY_ACTION "groupwise-calendar-add-proxy"
#define BOOK_RENAME_ACTION "groupwise-book-rename"

static gboolean	selected_source_is_renamable	(EShellView *shell_view);
#define JUNK_MENU "groupwise-junk-menu"
#define JUNK_ACTION "groupwise-junk-sender"
#define BLOCK_ACTION "groupwise-block-sender"
#define TRUST_ACTION "groupwise-trust-sender"
#define JUNK_SETTINGS_ACTION "groupwise-junk-settings"
#define RETRACT_ACTION "groupwise-mail-retract"
#define PURGE_ACTION "groupwise-mail-purge"
#define STATUS_ACTION "groupwise-mail-status"
#define RESEND_ACTION "groupwise-mail-resend"
#define ACCEPT_ACTION "groupwise-invitation-accept"
#define TENTATIVE_ACTION "groupwise-invitation-tentative"
#define DECLINE_ACTION "groupwise-invitation-decline"
#define DECLINE_MESSAGE_ACTION "groupwise-invitation-decline-message"
#define DELEGATE_ACTION "groupwise-invitation-delegate"

typedef struct {
	EExtension parent;
} EGroupwiseMailUI;

typedef struct {
	EExtensionClass parent_class;
} EGroupwiseMailUIClass;

GType e_groupwise_mail_ui_get_type (void);

G_DEFINE_DYNAMIC_TYPE (EGroupwiseMailUI, e_groupwise_mail_ui, E_TYPE_EXTENSION)

static EMailReader *
ref_reader (EShellView *shell_view)
{
	EShellContent *shell_content = e_shell_view_get_shell_content (shell_view);
	GObject *mail_view = NULL;

	if (shell_content && g_object_class_find_property (G_OBJECT_GET_CLASS (shell_content), "mail-view"))
		g_object_get (shell_content, "mail-view", &mail_view, NULL);
	if (mail_view && !E_IS_MAIL_READER (mail_view))
		g_clear_object (&mail_view);

	return (EMailReader *) mail_view;
}

/* The folder of the reader when it is the Trash of a writable GroupWise
 * account */
static CamelFolder *
ref_groupwise_trash (EMailReader *reader)
{
	CamelFolder *folder = e_mail_reader_ref_folder (reader);
	CamelFolderInfoFlags flags = 0;
	CamelProvider *provider;
	CamelSettings *settings;
	CamelStore *store;
	EMailSession *session;
	gboolean read_only = FALSE;

	if (!folder)
		return NULL;

	store = camel_folder_get_parent_store (folder);
	provider = store ? camel_service_get_provider (CAMEL_SERVICE (store)) : NULL;
	if (!provider || g_strcmp0 (provider->protocol, "groupwise") != 0) {
		g_object_unref (folder);
		return NULL;
	}

	session = e_mail_backend_get_session (e_mail_reader_get_backend (reader));
	if (!mail_folder_cache_get_folder_info_flags (e_mail_session_get_folder_cache (session), store,
		camel_folder_get_full_name (folder), &flags) ||
	    (flags & CAMEL_FOLDER_TYPE_MASK) != CAMEL_FOLDER_TYPE_TRASH) {
		g_object_unref (folder);
		return NULL;
	}

	settings = camel_service_ref_settings (CAMEL_SERVICE (store));
	if (settings && g_object_class_find_property (G_OBJECT_GET_CLASS (settings), "read-only"))
		g_object_get (settings, "read-only", &read_only, NULL);
	g_clear_object (&settings);
	if (read_only) {
		g_object_unref (folder);
		return NULL;
	}

	return folder;
}

typedef struct {
	EShellView *shell_view;
} RestoreData;

static void
restore_done_cb (GObject *source,
		 GAsyncResult *result,
		 gpointer user_data)
{
	RestoreData *data = user_data;
	GError *error = NULL;

	if (!camel_folder_synchronize_finish (CAMEL_FOLDER (source), result, &error) &&
	    !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
		EShellContent *shell_content = e_shell_view_get_shell_content (data->shell_view);

		e_alert_submit (E_ALERT_SINK (shell_content), "mail:async-error",
			_("restoring messages"), error ? error->message : "", NULL);
	}

	g_clear_error (&error);
	g_object_unref (data->shell_view);
	g_free (data);
}

static void
action_restore_cb (EUIAction *action,
		   GVariant *parameter,
		   gpointer user_data)
{
	EShellView *shell_view = user_data;
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = reader ? ref_groupwise_trash (reader) : NULL;
	GPtrArray *uids;
	RestoreData *data;
	guint ii;

	if (!folder) {
		g_clear_object (&reader);
		return;
	}

	uids = e_mail_reader_get_selected_uids (reader);
	for (ii = 0; uids && ii < uids->len; ii++)
		gw_folder_set_message_user_flag (folder, uids->pdata[ii], RESTORE_FLAG, TRUE);

	if (uids && uids->len > 0) {
		data = g_new0 (RestoreData, 1);
		data->shell_view = g_object_ref (shell_view);
		camel_folder_synchronize (folder, FALSE, G_PRIORITY_DEFAULT, NULL, restore_done_cb, data);
	}

	if (uids)
		g_ptr_array_unref (uids);
	g_object_unref (folder);
	g_object_unref (reader);
}

static ESourceRegistry *
shell_view_get_registry (EShellView *shell_view)
{
	/* (the shell's: in the calendar or contacts view there is no mail
	 * backend to ask) */
	return e_shell_get_registry (e_shell_backend_get_shell (e_shell_view_get_shell_backend (shell_view)));
}

/* ------------------------------------------------------------------ */
/* GroupWise Settings: the account in the folder list */

/* The account of the GroupWise account node selected in the folder list */
static ESource *
ref_selected_account (EShellView *shell_view)
{
	EShellSidebar *sidebar = e_shell_view_get_shell_sidebar (shell_view);
	EMFolderTree *folder_tree = NULL;
	CamelStore *store = NULL;
	ESource *account = NULL;

	g_object_get (sidebar, "folder-tree", &folder_tree, NULL);
	if (folder_tree && em_folder_tree_store_root_selected (folder_tree, &store) && store)
		account = e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view), CAMEL_SERVICE (store));
	g_clear_object (&store);
	g_clear_object (&folder_tree);

	return account;
}

/* Whether a folder of a GroupWise mailbox is selected in the folder list */
static gboolean
own_folder_selected (EShellView *shell_view)
{
	EShellSidebar *sidebar = e_shell_view_get_shell_sidebar (shell_view);
	EMFolderTree *folder_tree = NULL;
	CamelStore *store = NULL;
	ESource *account = NULL;
	gchar *full_name = NULL;
	gboolean own = FALSE;

	g_object_get (sidebar, "folder-tree", &folder_tree, NULL);
	if (folder_tree && em_folder_tree_get_selected (folder_tree, &store, &full_name) && store && full_name) {
		account = e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view), CAMEL_SERVICE (store));
		own = account != NULL;
	}
	g_clear_object (&account);
	g_clear_object (&store);
	g_clear_object (&folder_tree);
	g_free (full_name);

	return own;
}

/* Sharing is a page of the folder properties */
/* A phone message, from the mailbox whose folder is selected in the mail
 * view (when the window has one yet). In the "New" menu, from every view. */
static void
action_phone_message_cb (EUIAction *action,
			 GVariant *parameter,
			 gpointer user_data)
{
	EShellWindow *shell_window = user_data;
	EShellView *shell_view = e_shell_window_peek_shell_view (shell_window, "mail");
	EMFolderTree *folder_tree = NULL;
	CamelStore *store = NULL;
	ESource *account = NULL;
	gchar *full_name = NULL;

	if (shell_view)
		g_object_get (e_shell_view_get_shell_sidebar (shell_view), "folder-tree", &folder_tree, NULL);
	if (folder_tree && (em_folder_tree_get_selected (folder_tree, &store, &full_name) ||
	    em_folder_tree_store_root_selected (folder_tree, &store)) && store)
		account = e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view), CAMEL_SERVICE (store));
	e_groupwise_phone_message_new (shell_window, account);
	g_clear_object (&account);
	g_clear_object (&store);
	g_clear_object (&folder_tree);
	g_free (full_name);
}

/* File > New and the "New" button of the toolbar, once for a window */
static void
register_new_items (EShellWindow *shell_window)
{
	EUIActionEntry entries[] = {
		{ PHONE_MESSAGE_ACTION,
		  "call-start",
		  /* (translated here: Evolution looks the labels of this menu up in its own catalogue) */
		  _("_Phone Message"),
		  NULL,
		  _("Write a GroupWise phone message: who called, and what the caller wants"),
		  action_phone_message_cb, NULL, NULL, NULL }
	};

	if (g_object_get_data (G_OBJECT (shell_window), "groupwise-new-items"))
		return;
	g_object_set_data (G_OBJECT (shell_window), "groupwise-new-items", GINT_TO_POINTER (1));

	e_shell_window_register_new_item_actions (shell_window, "mail", entries, G_N_ELEMENTS (entries));

	/* The first entry registered is taken for the main one of the view
	 * (the one the "New" button itself starts): that stays the mail message */
	{
		EUIActionGroup *group = e_shell_window_get_ui_action_group (shell_window, "new-item");
		EUIAction *action = group ? e_ui_action_group_get_action (group, PHONE_MESSAGE_ACTION) : NULL;

		if (action)
			g_object_set_data (G_OBJECT (action), "primary", NULL);
	}
}

/* The store and the account of what is selected in the folder list (the
 * account node or a folder) when it is an own GroupWise account, not a
 * proxy account */
static ESource *
ref_selected_own_store (EShellView *shell_view,
			CamelStore **out_store)
{
	EMFolderTree *folder_tree = NULL;
	CamelStore *store = NULL;
	ESource *account = NULL;
	gchar *full_name = NULL;

	g_object_get (e_shell_view_get_shell_sidebar (shell_view), "folder-tree", &folder_tree, NULL);
	if (folder_tree && (em_folder_tree_get_selected (folder_tree, &store, &full_name) ||
	    em_folder_tree_store_root_selected (folder_tree, &store)) && store &&
	    !e_groupwise_ui_is_proxy_store (CAMEL_SERVICE (store)))
		account = e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view), CAMEL_SERVICE (store));
	if (account && out_store)
		*out_store = g_object_ref (store);
	g_clear_object (&store);
	g_clear_object (&folder_tree);
	g_free (full_name);

	return account;
}

static void
action_offline_prep_cb (EUIAction *action,
			GVariant *parameter,
			gpointer user_data)
{
	EShellView *shell_view = user_data;
	CamelStore *store = NULL;
	ESource *account = ref_selected_own_store (shell_view, &store);

	if (account)
		e_groupwise_offline_prep_show (shell_view, store, account);
	g_clear_object (&account);
	g_clear_object (&store);
}

static void
action_share_cb (EUIAction *action,
		 GVariant *parameter,
		 gpointer user_data)
{
	EShellView *shell_view = user_data;
	EUIActionGroup *action_group = e_ui_manager_get_action_group (e_shell_view_get_ui_manager (shell_view), "mail");
	EUIAction *properties = action_group ? e_ui_action_group_get_action (action_group, "mail-folder-properties") : NULL;

	if (properties) {
		e_groupwise_share_tab_select_next ();
		g_action_activate (G_ACTION (properties), NULL);
	}
}

static void
action_settings_cb (EUIAction *action,
		    GVariant *parameter,
		    gpointer user_data)
{
	EShellView *shell_view = user_data;
	ESource *account = ref_selected_account (shell_view);

	if (account) {
		e_groupwise_settings_window_show (GTK_WINDOW (e_shell_view_get_shell_window (shell_view)),
			shell_view_get_registry (shell_view), account, NULL);
		g_object_unref (account);
	}
}

/* ------------------------------------------------------------------ */
/* Junk Mail: the senders of messages onto the lists of GroupWise */

/* The folder of the reader when it is one of a writable GroupWise account
 * (of a proxy account: the lists of the other mailbox) */
static CamelFolder *
ref_groupwise_folder (EMailReader *reader)
{
	CamelFolder *folder = e_mail_reader_ref_folder (reader);
	CamelStore *store = folder ? camel_folder_get_parent_store (folder) : NULL;
	CamelProvider *provider = store ? camel_service_get_provider (CAMEL_SERVICE (store)) : NULL;
	CamelSettings *settings;
	gboolean read_only = FALSE;

	if (!provider || g_strcmp0 (provider->protocol, "groupwise") != 0) {
		g_clear_object (&folder);
		return NULL;
	}

	settings = camel_service_ref_settings (CAMEL_SERVICE (store));
	if (settings && g_object_class_find_property (G_OBJECT_GET_CLASS (settings), "read-only"))
		g_object_get (settings, "read-only", &read_only, NULL);
	g_clear_object (&settings);
	if (read_only)
		g_clear_object (&folder);

	return folder;
}

/* ------------------------------------------------------------------ */
/* Delete and Purge: as in the GroupWise client, the messages are gone from
 * every folder at once, without the Trash. The store does it: messages
 * marked deleted are purged on an expunge (see groupwise_folder_sync_deleted) */

typedef struct {
	EShellView *shell_view;
	CamelFolder *folder;
	GPtrArray *uids;
} PurgeData;

static void
purge_data_free (PurgeData *data)
{
	g_clear_object (&data->shell_view);
	g_clear_object (&data->folder);
	g_ptr_array_unref (data->uids);
	g_free (data);
}

static void
purge_thread (GTask *task,
	      gpointer source_object,
	      gpointer task_data,
	      GCancellable *cancellable)
{
	PurgeData *data = task_data;
	GError *error = NULL;
	guint ii;

	/* Deletions still to be sent go first, normally: an expunge purges
	 * every message marked deleted in the folder */
	if (!camel_folder_synchronize_sync (data->folder, FALSE, cancellable, &error)) {
		g_task_return_error (task, error);
		return;
	}

	camel_folder_freeze (data->folder);
	for (ii = 0; ii < data->uids->len; ii++)
		camel_folder_set_message_flags (data->folder, data->uids->pdata[ii],
			CAMEL_MESSAGE_DELETED | CAMEL_MESSAGE_SEEN, CAMEL_MESSAGE_DELETED | CAMEL_MESSAGE_SEEN);
	camel_folder_thaw (data->folder);

	if (camel_folder_expunge_sync (data->folder, cancellable, &error))
		g_task_return_boolean (task, TRUE);
	else
		g_task_return_error (task, error);
}

static void
purge_done_cb (GObject *source_object,
	       GAsyncResult *result,
	       gpointer user_data)
{
	PurgeData *data = g_task_get_task_data (G_TASK (result));
	GError *error = NULL;

	if (!g_task_propagate_boolean (G_TASK (result), &error) &&
	    !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED))
		e_alert_submit (E_ALERT_SINK (e_shell_view_get_shell_content (data->shell_view)), "mail:async-error",
			_("purging the messages"), error ? error->message : "", NULL);
	g_clear_error (&error);
}

static void
action_purge_cb (EUIAction *action,
		 GVariant *parameter,
		 gpointer user_data)
{
	EShellView *shell_view = user_data;
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = reader ? ref_groupwise_folder (reader) : NULL;
	GPtrArray *uids = folder ? e_mail_reader_get_selected_uids (reader) : NULL;
	GtkWindow *parent = GTK_WINDOW (e_shell_view_get_shell_window (shell_view));
	CamelStore *store = folder ? camel_folder_get_parent_store (folder) : NULL;
	GtkWidget *dialog;

	if (!uids || uids->len == 0)
		goto out;

	if (CAMEL_IS_OFFLINE_STORE (store) && !camel_offline_store_get_online (CAMEL_OFFLINE_STORE (store))) {
		dialog = gtk_message_dialog_new (parent, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
			GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE, "%s", _("Purging needs a connection to the server"));
		gtk_message_dialog_format_secondary_text (GTK_MESSAGE_DIALOG (dialog), "%s",
			_("Delete the messages instead: they go to the Trash with the next connection."));
		gtk_dialog_run (GTK_DIALOG (dialog));
		gtk_widget_destroy (dialog);
		goto out;
	}

	/* The words of the GroupWise client */
	dialog = gtk_message_dialog_new (parent, GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		GTK_MESSAGE_WARNING, GTK_BUTTONS_NONE, "%s",
		_("Messages that are deleted and purged cannot be restored.\nContinue?"));
	gtk_dialog_add_button (GTK_DIALOG (dialog), _("_Cancel"), GTK_RESPONSE_CANCEL);
	gtk_style_context_add_class (gtk_widget_get_style_context (
		gtk_dialog_add_button (GTK_DIALOG (dialog), _("Delete and _Purge"), GTK_RESPONSE_OK)),
		"destructive-action");
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_CANCEL);

	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		PurgeData *data = g_new0 (PurgeData, 1);
		GTask *task;

		data->shell_view = g_object_ref (shell_view);
		data->folder = g_object_ref (folder);
		data->uids = g_ptr_array_ref (uids);
		task = g_task_new (NULL, NULL, purge_done_cb, NULL);
		g_task_set_task_data (task, data, (GDestroyNotify) purge_data_free);
		g_task_run_in_thread (task, purge_thread);
		g_object_unref (task);
	}
	gtk_widget_destroy (dialog);

 out:
	if (uids)
		g_ptr_array_unref (uids);
	g_clear_object (&folder);
	g_clear_object (&reader);
}

/* The sender addresses of the messages, each once */
static GPtrArray *
dup_senders (CamelFolder *folder,
	     GPtrArray *uids)
{
	GPtrArray *senders = g_ptr_array_new_with_free_func (g_free);
	guint ii;

	for (ii = 0; uids && ii < uids->len; ii++) {
		CamelMessageInfo *info = camel_folder_get_message_info (folder, uids->pdata[ii]);
		CamelInternetAddress *address = camel_internet_address_new ();
		const gchar *email = NULL;

		if (info && camel_address_decode (CAMEL_ADDRESS (address), camel_message_info_get_from (info)) > 0 &&
		    camel_internet_address_get (address, 0, NULL, &email) && email && strchr (email, '@')) {
			guint jj;
			gboolean known = FALSE;

			for (jj = 0; jj < senders->len && !known; jj++)
				known = g_ascii_strcasecmp (senders->pdata[jj], email) == 0;
			if (!known)
				g_ptr_array_add (senders, g_ascii_strdown (email, -1));
		}
		g_object_unref (address);
		g_clear_object (&info);
	}

	return senders;
}

typedef struct {
	EShellView *shell_view;
	CamelFolder *folder;
	GPtrArray *uids;
	GPtrArray *matches;
	gboolean domains;
	EGwJunkList list;
	ESourceRegistry *registry;
	ESource *account;
} JunkData;

static void
junk_data_free (JunkData *data)
{
	g_object_unref (data->shell_view);
	g_object_unref (data->folder);
	g_ptr_array_unref (data->uids);
	g_ptr_array_unref (data->matches);
	g_object_unref (data->registry);
	g_object_unref (data->account);
	g_free (data);
}

static void
junk_thread (GTask *task,
	     gpointer source_object,
	     gpointer task_data,
	     GCancellable *cancellable)
{
	JunkData *data = task_data;
	GPtrArray *entries = NULL;
	EGwConnection *cnc;
	GError *error = NULL;
	gboolean success;
	guint ii;

	cnc = e_groupwise_ui_connect_sync (data->registry, data->account, cancellable, &error);
	if (cnc)
		entries = e_gw_connection_get_junk_entries_sync (cnc, cancellable, &error);
	success = entries != NULL;
	for (ii = 0; success && ii < data->matches->len; ii++)
		success = e_gw_connection_put_junk_entry_sync (cnc, data->matches->pdata[ii], data->domains, data->list,
			entries, cancellable, &error);
	if (entries)
		g_ptr_array_unref (entries);
	if (cnc) {
		e_gw_connection_logout_sync (cnc, NULL);
		g_object_unref (cnc);
	}

	if (success)
		g_task_return_boolean (task, TRUE);
	else
		g_task_return_error (task, error);
}

static void
junk_done (GObject *source_object,
	   GAsyncResult *result,
	   gpointer user_data)
{
	JunkData *data = g_task_get_task_data (G_TASK (result));
	GError *error = NULL;
	guint ii;

	if (!g_task_propagate_boolean (G_TASK (result), &error)) {
		e_alert_submit (E_ALERT_SINK (e_shell_view_get_shell_content (data->shell_view)), "mail:async-error",
			_("updating the junk mail lists"), error ? error->message : "", NULL);
		g_clear_error (&error);
		return;
	}

	/* Junk and blocked into the Junk Mail folder, trusted out of it (the
	 * provider moves them; the lists are set, nothing to learn) */
	for (ii = 0; ii < data->uids->len; ii++) {
		if (data->list == E_GW_JUNK_LIST_TRUST)
			camel_folder_set_message_flags (data->folder, data->uids->pdata[ii],
				CAMEL_MESSAGE_JUNK | CAMEL_MESSAGE_NOTJUNK, CAMEL_MESSAGE_NOTJUNK);
		else
			camel_folder_set_message_flags (data->folder, data->uids->pdata[ii],
				CAMEL_MESSAGE_JUNK | CAMEL_MESSAGE_NOTJUNK, CAMEL_MESSAGE_JUNK);
	}
	camel_folder_synchronize (data->folder, FALSE, G_PRIORITY_DEFAULT, NULL, NULL, NULL);
}

static void
junk_sender (EShellView *shell_view,
	     EGwJunkList list)
{
	static const struct {
		const gchar *title;
		const gchar *explanation;
		const gchar *button;
	} texts[] = {
		{ N_("Junk the Sender"), N_("Future mail goes into the Junk Mail folder; this message goes there now."), N_("_Junk") },
		{ N_("Block the Sender"), N_("Future mail is not delivered; this message goes into the Junk Mail folder."), N_("_Block") },
		{ N_("Trust the Sender"), N_("Mail from the sender is never junk; this message goes back into the Mailbox."), N_("_Trust") }
	};
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = reader ? ref_groupwise_folder (reader) : NULL;
	GtkWidget *dialog, *box, *label, *by_address, *by_domain;
	GPtrArray *uids = NULL, *senders = NULL;
	ESource *account = NULL;
	gchar *text, *domain;

	if (folder) {
		uids = e_mail_reader_get_selected_uids (reader);
		senders = dup_senders (folder, uids);
		account = e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view),
			CAMEL_SERVICE (camel_folder_get_parent_store (folder)));
	}
	if (!senders || senders->len == 0 || !account) {
		g_clear_pointer (&uids, g_ptr_array_unref);
		g_clear_pointer (&senders, g_ptr_array_unref);
		g_clear_object (&account);
		g_clear_object (&folder);
		g_clear_object (&reader);
		return;
	}

	dialog = gtk_dialog_new_with_buttons (_(texts[list].title), GTK_WINDOW (e_shell_view_get_shell_window (shell_view)),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL, _(texts[list].button), GTK_RESPONSE_OK, NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
	box = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
	gtk_container_set_border_width (GTK_CONTAINER (box), 12);
	gtk_box_set_spacing (GTK_BOX (box), 6);

	label = gtk_label_new (_(texts[list].explanation));
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 55);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);

	domain = strchr (senders->pdata[0], '@') + 1;
	if (senders->len == 1)
		text = g_strdup_printf (_("Only the _address %s"), (const gchar *) senders->pdata[0]);
	else
		text = g_strdup_printf (_("Only the _addresses of the %u senders"), senders->len);
	by_address = gtk_radio_button_new_with_mnemonic (NULL, text);
	g_free (text);
	if (senders->len == 1)
		text = g_strdup_printf (_("The whole _domain %s (with its subdomains)"), domain);
	else
		text = g_strdup (_("Their whole _domains (with their subdomains)"));
	by_domain = gtk_radio_button_new_with_mnemonic_from_widget (GTK_RADIO_BUTTON (by_address), text);
	g_free (text);
	gtk_box_pack_start (GTK_BOX (box), by_address, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (box), by_domain, FALSE, FALSE, 0);

	label = gtk_label_new (_("This applies to Internet mail only; the lists are in the GroupWise Settings "
		"of the account."));
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 55);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_widget_set_margin_top (label, 6);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);
	gtk_widget_show_all (box);

	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		JunkData *data = g_new0 (JunkData, 1);
		GTask *task;
		guint ii;

		data->shell_view = g_object_ref (shell_view);
		data->folder = g_object_ref (folder);
		data->uids = g_ptr_array_ref (uids);
		data->list = list;
		data->registry = g_object_ref (shell_view_get_registry (shell_view));
		data->account = g_object_ref (account);
		data->domains = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (by_domain));
		data->matches = g_ptr_array_new_with_free_func (g_free);
		for (ii = 0; ii < senders->len; ii++) {
			const gchar *match = data->domains ? strchr (senders->pdata[ii], '@') + 1 : senders->pdata[ii];
			guint jj;
			gboolean known = FALSE;

			for (jj = 0; jj < data->matches->len && !known; jj++)
				known = g_ascii_strcasecmp (data->matches->pdata[jj], match) == 0;
			if (!known)
				g_ptr_array_add (data->matches, g_strdup (match));
		}

		task = g_task_new (NULL, NULL, junk_done, NULL);
		g_task_set_task_data (task, data, (GDestroyNotify) junk_data_free);
		g_task_run_in_thread (task, junk_thread);
		g_object_unref (task);
	}
	gtk_widget_destroy (dialog);

	g_ptr_array_unref (uids);
	g_ptr_array_unref (senders);
	g_object_unref (account);
	g_object_unref (folder);
	g_object_unref (reader);
}

static void
action_junk_cb (EUIAction *action,
		GVariant *parameter,
		gpointer user_data)
{
	junk_sender (user_data, E_GW_JUNK_LIST_JUNK);
}

static void
action_block_cb (EUIAction *action,
		 GVariant *parameter,
		 gpointer user_data)
{
	junk_sender (user_data, E_GW_JUNK_LIST_BLOCK);
}

static void
action_trust_cb (EUIAction *action,
		 GVariant *parameter,
		 gpointer user_data)
{
	junk_sender (user_data, E_GW_JUNK_LIST_TRUST);
}

static void
action_junk_settings_cb (EUIAction *action,
			 GVariant *parameter,
			 gpointer user_data)
{
	EShellView *shell_view = user_data;
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = reader ? ref_groupwise_folder (reader) : NULL;
	ESource *account = folder ? e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view),
		CAMEL_SERVICE (camel_folder_get_parent_store (folder))) : NULL;

	if (account)
		e_groupwise_settings_window_show (GTK_WINDOW (e_shell_view_get_shell_window (shell_view)),
			shell_view_get_registry (shell_view), account, e_groupwise_junk_tab ());
	g_clear_object (&account);
	g_clear_object (&folder);
	g_clear_object (&reader);
}

/* ------------------------------------------------------------------ */
/* Sent Items: delivery status and retract */

/* The folder of the reader when it is the Sent Items of a GroupWise
 * account; @out_read_only: the account is only read */
static CamelFolder *
ref_groupwise_sent (EMailReader *reader,
		    gboolean *out_read_only)
{
	CamelFolder *folder = e_mail_reader_ref_folder (reader);
	CamelFolderInfoFlags flags = 0;
	CamelStore *store = folder ? camel_folder_get_parent_store (folder) : NULL;
	CamelProvider *provider = store ? camel_service_get_provider (CAMEL_SERVICE (store)) : NULL;
	CamelSettings *settings;
	EMailSession *session;
	gboolean read_only = FALSE;

	if (!provider || g_strcmp0 (provider->protocol, "groupwise") != 0) {
		g_clear_object (&folder);
		return NULL;
	}

	session = e_mail_backend_get_session (e_mail_reader_get_backend (reader));
	if (!mail_folder_cache_get_folder_info_flags (e_mail_session_get_folder_cache (session), store,
		camel_folder_get_full_name (folder), &flags) ||
	    (flags & CAMEL_FOLDER_TYPE_MASK) != CAMEL_FOLDER_TYPE_SENT) {
		g_object_unref (folder);
		return NULL;
	}

	settings = camel_service_ref_settings (CAMEL_SERVICE (store));
	if (settings && g_object_class_find_property (G_OBJECT_GET_CLASS (settings), "read-only"))
		g_object_get (settings, "read-only", &read_only, NULL);
	g_clear_object (&settings);
	if (out_read_only)
		*out_read_only = read_only;

	return folder;
}

static gchar *
dup_subject (CamelFolder *folder,
	     const gchar *uid)
{
	CamelMessageInfo *info = camel_folder_get_message_info (folder, uid);
	gchar *subject = info ? g_strdup (camel_message_info_get_subject (info)) : NULL;

	g_clear_object (&info);

	return subject;
}

typedef enum {
	SENT_STATUS,
	SENT_RETRACT,
	SENT_RESEND
} SentAction;

static void
sent_action (EShellView *shell_view,
	     SentAction what)
{
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = reader ? ref_groupwise_sent (reader, NULL) : NULL;
	ESource *account = folder ? e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view),
		CAMEL_SERVICE (camel_folder_get_parent_store (folder))) : NULL;
	GPtrArray *uids = account ? e_mail_reader_get_selected_uids (reader) : NULL;

	if (uids && uids->len > 0) {
		GtkWindow *window = GTK_WINDOW (e_shell_view_get_shell_window (shell_view));
		gchar *subject = dup_subject (folder, uids->pdata[0]);

		if (what == SENT_RETRACT)
			e_groupwise_sent_retract (window, E_ALERT_SINK (e_shell_view_get_shell_content (shell_view)),
				shell_view_get_registry (shell_view), account, uids, subject);
		else if (what == SENT_RESEND)
			e_groupwise_sent_resend (e_shell_window_get_shell (e_shell_view_get_shell_window (shell_view)),
				E_ALERT_SINK (e_shell_view_get_shell_content (shell_view)),
				shell_view_get_registry (shell_view), account, folder, uids->pdata[0], subject);
		else
			e_groupwise_sent_status_show (window, shell_view_get_registry (shell_view), account,
				uids->pdata[0], subject);
		g_free (subject);
	}

	g_clear_pointer (&uids, g_ptr_array_unref);
	g_clear_object (&account);
	g_clear_object (&folder);
	g_clear_object (&reader);
}

static void
action_retract_cb (EUIAction *action,
		   GVariant *parameter,
		   gpointer user_data)
{
	sent_action (user_data, SENT_RETRACT);
}

static void
action_resend_cb (EUIAction *action,
		  GVariant *parameter,
		  gpointer user_data)
{
	sent_action (user_data, SENT_RESEND);
}

static void
action_status_cb (EUIAction *action,
		  GVariant *parameter,
		  gpointer user_data)
{
	sent_action (user_data, SENT_STATUS);
}

/* The notification of a shared folder, when it alone is selected in a
 * folder of a writable GroupWise account: its UID */
static gchar *
dup_selected_share_offer (EMailReader *reader,
			  CamelFolder **out_folder)
{
	CamelFolder *folder = ref_groupwise_folder (reader);
	GPtrArray *uids = folder ? e_mail_reader_get_selected_uids (reader) : NULL;
	gchar *uid = NULL;

	if (uids && uids->len == 1 && e_groupwise_share_accept_is_notification (folder, uids->pdata[0]))
		uid = g_strdup (uids->pdata[0]);
	g_clear_pointer (&uids, g_ptr_array_unref);
	if (uid && out_folder)
		*out_folder = folder;
	else
		g_clear_object (&folder);

	return uid;
}

static void
action_accept_share_cb (EUIAction *action,
			GVariant *parameter,
			gpointer user_data)
{
	EShellView *shell_view = user_data;
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = NULL;
	gchar *uid = reader ? dup_selected_share_offer (reader, &folder) : NULL;
	ESource *account = uid ? e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view),
		CAMEL_SERVICE (camel_folder_get_parent_store (folder))) : NULL;

	if (account)
		e_groupwise_share_accept_run (shell_view, shell_view_get_registry (shell_view), account, folder, uid);

	g_clear_object (&account);
	g_clear_object (&folder);
	g_clear_object (&reader);
	g_free (uid);
}

/* Answering appointments, tasks and notes from the message list */
static void
answer_invitations (EShellView *shell_view,
		    EGroupwiseInvitationAnswer answer)
{
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *folder = reader ? ref_groupwise_folder (reader) : NULL;
	ESource *account = folder ? e_groupwise_ui_ref_account_source (shell_view_get_registry (shell_view),
		CAMEL_SERVICE (camel_folder_get_parent_store (folder))) : NULL;
	GPtrArray *uids = account ? e_mail_reader_get_selected_uids (reader) : NULL;

	if (uids && uids->len > 0)
		e_groupwise_invitation_answer (shell_view, shell_view_get_registry (shell_view), account, folder,
			uids, answer);

	g_clear_pointer (&uids, g_ptr_array_unref);
	g_clear_object (&account);
	g_clear_object (&folder);
	g_clear_object (&reader);
}

static void
action_accept_cb (EUIAction *action,
		  GVariant *parameter,
		  gpointer user_data)
{
	answer_invitations (user_data, E_GROUPWISE_INVITATION_ACCEPT);
}

static void
action_tentative_cb (EUIAction *action,
		     GVariant *parameter,
		     gpointer user_data)
{
	answer_invitations (user_data, E_GROUPWISE_INVITATION_TENTATIVE);
}

static void
action_decline_cb (EUIAction *action,
		   GVariant *parameter,
		   gpointer user_data)
{
	answer_invitations (user_data, E_GROUPWISE_INVITATION_DECLINE);
}

static void
action_decline_message_cb (EUIAction *action,
			   GVariant *parameter,
			   gpointer user_data)
{
	answer_invitations (user_data, E_GROUPWISE_INVITATION_DECLINE_WITH_MESSAGE);
}

static void
action_delegate_cb (EUIAction *action,
		    GVariant *parameter,
		    gpointer user_data)
{
	answer_invitations (user_data, E_GROUPWISE_INVITATION_DELEGATE);
}

static void
set_visible (EUIActionGroup *action_group,
	     const gchar *name,
	     gboolean visible)
{
	EUIAction *action = action_group ? e_ui_action_group_get_action (action_group, name) : NULL;

	if (action)
		e_ui_action_set_visible (action, visible);
}

/* The folder the reader shows now: the rules of the folder left and of
 * the folder opened */
static void
folder_loaded_cb (EMailReader *reader,
		  EShellView *shell_view)
{
	CamelFolder *folder = e_mail_reader_ref_folder (reader);
	CamelFolder *left = g_object_get_data (G_OBJECT (reader), "groupwise-rule-folder");

	e_groupwise_rule_runner_folder_changed (shell_view_get_registry (shell_view), left, folder);
	g_object_set_data_full (G_OBJECT (reader), "groupwise-rule-folder", folder, folder ? g_object_unref : NULL);
}

/* A double click opens a message; on the notification of a shared folder
 * it asks to install the folder, as opening it does in the GroupWise
 * client. (The menu and the keyboard still open it as a message.) */
static void
double_click_cb (GtkWidget *message_list,
		 gint row,
		 gpointer path,
		 gint col,
		 GdkEvent *event,
		 gpointer user_data)
{
	EShellView *shell_view = user_data;
	EMailReader *reader = ref_reader (shell_view);
	EUIAction *action;
	gchar *offer;

	if (!reader)
		return;

	/* As Evolution's own handler: columns that handle their own state */
	if (!MESSAGE_LIST_COLUMN_IS_ACTIVE (col)) {
		offer = dup_selected_share_offer (reader, NULL);
		action = offer ? e_ui_action_group_get_action (e_ui_manager_get_action_group (
			e_shell_view_get_ui_manager (shell_view), "mail"), ACCEPT_SHARE_ACTION) :
			e_mail_reader_get_action (reader, "mail-message-open");
		if (action)
			g_action_activate (G_ACTION (action), NULL);
		g_free (offer);
	}
	g_object_unref (reader);
}

static void
watch_reader (EShellView *shell_view,
	      EMailReader *reader)
{
	GtkWidget *message_list;
	guint signal_id;
	gulong handler;

	if (!reader || g_object_get_data (G_OBJECT (reader), "groupwise-rule-watch"))
		return;

	g_object_set_data (G_OBJECT (reader), "groupwise-rule-watch", GINT_TO_POINTER (1));
	g_signal_connect (reader, "folder-loaded", G_CALLBACK (folder_loaded_cb), shell_view);

	/* Evolution's handler of the double click gives way to one that
	 * knows the notification of a shared folder; without it nothing changes */
	message_list = e_mail_reader_get_message_list (reader);
	signal_id = message_list ? g_signal_lookup ("double-click", G_OBJECT_TYPE (message_list)) : 0;
	handler = signal_id ? g_signal_handler_find (message_list, G_SIGNAL_MATCH_ID | G_SIGNAL_MATCH_DATA,
		signal_id, 0, NULL, NULL, reader) : 0;
	if (handler) {
		g_signal_handler_block (message_list, handler);
		g_signal_connect (message_list, "double-click", G_CALLBACK (double_click_cb), shell_view);
	}
}

static void
update_actions_cb (EShellView *shell_view,
		   gpointer user_data)
{
	EUIActionGroup *action_group;
	EMailReader *reader = ref_reader (shell_view);
	CamelFolder *trash = reader ? ref_groupwise_trash (reader) : NULL;
	CamelFolder *folder = reader ? ref_groupwise_folder (reader) : NULL;
	ESource *account = ref_selected_account (shell_view);
	GPtrArray *uids = folder ? e_mail_reader_get_selected_uids (reader) : NULL;
	gboolean sent_read_only = TRUE;
	CamelFolder *sent = reader ? ref_groupwise_sent (reader, &sent_read_only) : NULL;
	guint selected = 0;

	/* The reader exists by now */
	watch_reader (shell_view, reader);

	action_group = e_ui_manager_get_action_group (e_shell_view_get_ui_manager (shell_view), "mail");
	set_visible (action_group, RESTORE_ACTION, trash != NULL);
	set_visible (action_group, SETTINGS_ACTION, account != NULL);
	{
		ESource *own = ref_selected_own_store (shell_view, NULL);

		set_visible (action_group, OFFLINE_PREP_ACTION, own != NULL);
		g_clear_object (&own);
	}
	set_visible (action_group, SHARE_ACTION, !account && own_folder_selected (shell_view));
	{
		gchar *offer = reader ? dup_selected_share_offer (reader, NULL) : NULL;

		set_visible (action_group, ACCEPT_SHARE_ACTION, offer != NULL);
		g_free (offer);
	}
	/* Messages of GroupWise, not in the Trash */
	set_visible (action_group, JUNK_MENU, folder && !trash && uids && uids->len > 0);
	set_visible (action_group, JUNK_ACTION, folder && !trash);
	set_visible (action_group, PURGE_ACTION, folder && uids && uids->len > 0);
	set_visible (action_group, BLOCK_ACTION, folder && !trash);
	set_visible (action_group, TRUST_ACTION, folder && !trash);
	set_visible (action_group, JUNK_SETTINGS_ACTION, folder && !trash);
	/* Invitations among the selected messages (not in the Trash nor in
	 * Sent Items; folder: only of a writable account) */
	{
		gboolean invitation = FALSE, appointment = FALSE;
		guint ii;

		for (ii = 0; folder && !trash && !sent && uids && ii < uids->len && !appointment; ii++) {
			gboolean is_appointment = FALSE;

			if (e_groupwise_invitation_is (folder, uids->pdata[ii], &is_appointment)) {
				invitation = TRUE;
				appointment = is_appointment;
			}
		}
		set_visible (action_group, ACCEPT_ACTION, invitation);
		set_visible (action_group, TENTATIVE_ACTION, appointment);
		set_visible (action_group, DECLINE_ACTION, invitation);
		set_visible (action_group, DECLINE_MESSAGE_ACTION, invitation);
		set_visible (action_group, DELEGATE_ACTION, invitation);
	}
	/* Sent Items: what happened to a message, and taking messages back */
	if (sent) {
		GPtrArray *sent_uids = e_mail_reader_get_selected_uids (reader);

		selected = sent_uids ? sent_uids->len : 0;
		g_clear_pointer (&sent_uids, g_ptr_array_unref);
	}
	set_visible (action_group, STATUS_ACTION, sent && selected == 1);
	set_visible (action_group, RETRACT_ACTION, sent && !sent_read_only && selected > 0);
	set_visible (action_group, RESEND_ACTION, sent && !sent_read_only && selected == 1);
	g_clear_object (&sent);

	g_clear_pointer (&uids, g_ptr_array_unref);
	g_clear_object (&account);
	g_clear_object (&folder);
	g_clear_object (&trash);
	g_clear_object (&reader);
}

static EUIElement *
copy_element_deep (EUIElement *elem)
{
	EUIElement *copy = e_ui_element_copy (elem);
	guint ii;

	for (ii = 0; ii < e_ui_element_get_n_children (elem); ii++)
		e_ui_element_add_child (copy, copy_element_deep (e_ui_element_get_child (elem, ii)));

	return copy;
}

/* Merged items land at the end of the menu; the answers to an invitation
 * and Restore belong on top, as in the GroupWise client. The parser has no
 * way to insert elsewhere, so what was before them moves behind them (as
 * copies, children included). */
#define TOP_ITEMS 7	/* Accept, Tentative, Decline, Decline with Message, Delegate, Restore, separator */

static void
move_top_items (EUIManager *ui_manager)
{
	EUIElement *root = e_ui_parser_get_root (e_ui_manager_get_parser (ui_manager));
	EUIElement *popup = root ? e_ui_element_get_child_by_id (root, "mail-message-popup") : NULL;
	EUIElement *item;
	GPtrArray *before;
	guint n, ii;

	n = popup ? e_ui_element_get_n_children (popup) : 0;
	if (n <= TOP_ITEMS)
		return;

	item = e_ui_element_get_child (popup, n - TOP_ITEMS);
	if (e_ui_element_get_kind (item) != E_UI_ELEMENT_KIND_ITEM ||
	    g_strcmp0 (e_ui_element_item_get_action (item), ACCEPT_ACTION) != 0)
		return;

	before = g_ptr_array_new ();
	for (ii = 0; ii < n - TOP_ITEMS; ii++)
		g_ptr_array_add (before, copy_element_deep (e_ui_element_get_child (popup, ii)));
	for (ii = 0; ii < n - TOP_ITEMS; ii++)
		e_ui_element_remove_child (popup, e_ui_element_get_child (popup, 0));
	for (ii = 0; ii < before->len; ii++)
		e_ui_element_add_child (popup, before->pdata[ii]);
	g_ptr_array_unref (before);

	e_ui_manager_changed (ui_manager);
}

/* The Junk Mail submenu and Evolution's "Add Sender to Address Book" (the
 * GroupWise client offers it in the Junk Mail folder), merged at the end of
 * the menu, go right after Evolution's own junk items */
static void
move_junk_menu (EUIManager *ui_manager)
{
	EUIElement *root = e_ui_parser_get_root (e_ui_manager_get_parser (ui_manager));
	EUIElement *popup = root ? e_ui_element_get_child_by_id (root, "mail-message-popup") : NULL;
	GPtrArray *order;
	guint n, ii, anchor = G_MAXUINT;

	/* The submenu and "Add Sender to Address Book" are the last two */
	n = popup ? e_ui_element_get_n_children (popup) : 0;
	if (n < 3 || e_ui_element_get_kind (e_ui_element_get_child (popup, n - 2)) != E_UI_ELEMENT_KIND_SUBMENU ||
	    g_strcmp0 (e_ui_element_submenu_get_action (e_ui_element_get_child (popup, n - 2)), JUNK_MENU) != 0)
		return;

	for (ii = 0; ii + 2 < n; ii++) {
		EUIElement *child = e_ui_element_get_child (popup, ii);

		if (e_ui_element_get_kind (child) == E_UI_ELEMENT_KIND_ITEM &&
		    g_str_has_prefix (e_ui_element_item_get_action (child), "mail-mark-notjunk"))
			anchor = ii;
	}
	if (anchor == G_MAXUINT)
		return;

	order = g_ptr_array_new ();
	for (ii = 0; ii + 2 < n; ii++) {
		g_ptr_array_add (order, copy_element_deep (e_ui_element_get_child (popup, ii)));
		if (ii == anchor) {
			g_ptr_array_add (order, copy_element_deep (e_ui_element_get_child (popup, n - 2)));
			g_ptr_array_add (order, copy_element_deep (e_ui_element_get_child (popup, n - 1)));
		}
	}
	for (ii = 0; ii < n; ii++)
		e_ui_element_remove_child (popup, e_ui_element_get_child (popup, 0));
	for (ii = 0; ii < order->len; ii++)
		e_ui_element_add_child (popup, order->pdata[ii]);
	g_ptr_array_unref (order);

	e_ui_manager_changed (ui_manager);
}

/* An item merged at the end of a menu goes right after @anchor */
static void
move_item_after (EUIManager *ui_manager,
		 const gchar *menu_id,
		 const gchar *action,
		 const gchar *anchor)
{
	EUIElement *root = e_ui_parser_get_root (e_ui_manager_get_parser (ui_manager));
	EUIElement *menu = root ? e_ui_element_get_child_by_id (root, menu_id) : NULL;
	EUIElement *last;
	GPtrArray *order;
	guint n, ii, at = G_MAXUINT;

	n = menu ? e_ui_element_get_n_children (menu) : 0;
	if (n < 2)
		return;
	last = e_ui_element_get_child (menu, n - 1);
	if (e_ui_element_get_kind (last) != E_UI_ELEMENT_KIND_ITEM ||
	    g_strcmp0 (e_ui_element_item_get_action (last), action) != 0)
		return;

	for (ii = 0; ii + 1 < n && at == G_MAXUINT; ii++) {
		EUIElement *child = e_ui_element_get_child (menu, ii);

		if (e_ui_element_get_kind (child) == E_UI_ELEMENT_KIND_ITEM &&
		    g_strcmp0 (e_ui_element_item_get_action (child), anchor) == 0)
			at = ii;
	}
	if (at == G_MAXUINT)
		return;

	order = g_ptr_array_new ();
	for (ii = 0; ii + 1 < n; ii++) {
		g_ptr_array_add (order, copy_element_deep (e_ui_element_get_child (menu, ii)));
		if (ii == at)
			g_ptr_array_add (order, copy_element_deep (last));
	}
	for (ii = 0; ii < n; ii++)
		e_ui_element_remove_child (menu, e_ui_element_get_child (menu, 0));
	for (ii = 0; ii < order->len; ii++)
		e_ui_element_add_child (menu, order->pdata[ii]);
	g_ptr_array_unref (order);

	e_ui_manager_changed (ui_manager);
}

/* Sharing is a page of the folder properties: its item, merged at the end
 * of the menu of a folder, goes right above the properties */
static void
move_share_item (EUIManager *ui_manager)
{
	EUIElement *root = e_ui_parser_get_root (e_ui_manager_get_parser (ui_manager));
	EUIElement *popup = root ? e_ui_element_get_child_by_id (root, "mail-folder-popup") : NULL;
	EUIElement *last;
	GPtrArray *order;
	guint n, ii, anchor = G_MAXUINT;

	n = popup ? e_ui_element_get_n_children (popup) : 0;
	last = n ? e_ui_element_get_child (popup, n - 1) : NULL;
	if (!last || e_ui_element_get_kind (last) != E_UI_ELEMENT_KIND_ITEM ||
	    g_strcmp0 (e_ui_element_item_get_action (last), SHARE_ACTION) != 0)
		return;

	for (ii = 0; ii + 1 < n && anchor == G_MAXUINT; ii++) {
		EUIElement *child = e_ui_element_get_child (popup, ii);

		if (e_ui_element_get_kind (child) == E_UI_ELEMENT_KIND_ITEM &&
		    g_strcmp0 (e_ui_element_item_get_action (child), "mail-folder-properties") == 0)
			anchor = ii;
	}
	if (anchor == G_MAXUINT)
		return;

	order = g_ptr_array_new ();
	for (ii = 0; ii + 1 < n; ii++) {
		if (ii == anchor)
			g_ptr_array_add (order, copy_element_deep (last));
		g_ptr_array_add (order, copy_element_deep (e_ui_element_get_child (popup, ii)));
	}
	for (ii = 0; ii < n; ii++)
		e_ui_element_remove_child (popup, e_ui_element_get_child (popup, 0));
	for (ii = 0; ii < order->len; ii++)
		e_ui_element_add_child (popup, order->pdata[ii]);
	g_ptr_array_unref (order);

	e_ui_manager_changed (ui_manager);
}

/* ------------------------------------------------------------------ */
/* Proxy accounts in grey in the folder list */

static void
paint_proxy_row (GtkTreeModel *model,
		 GtkTreeIter *iter)
{
	static const GdkRGBA grey = { 0.5, 0.5, 0.5, 1.0 };
	CamelStore *store = NULL;
	GdkRGBA *rgba = NULL;

	gtk_tree_model_get (model, iter, COL_OBJECT_CAMEL_STORE, &store, COL_RGBA_FOREGROUND_RGBA, &rgba, -1);
	/* A colour the user gave a folder stays */
	if (store && !rgba && e_groupwise_ui_is_proxy_store (CAMEL_SERVICE (store)))
		gtk_tree_store_set (GTK_TREE_STORE (model), iter, COL_RGBA_FOREGROUND_RGBA, &grey, -1);
	g_clear_pointer (&rgba, gdk_rgba_free);
	g_clear_object (&store);
}

static void
folder_tree_row_changed_cb (GtkTreeModel *model,
			    GtkTreePath *path,
			    GtkTreeIter *iter,
			    gpointer user_data)
{
	paint_proxy_row (model, iter);
}

static gboolean
paint_existing_row (GtkTreeModel *model,
		    GtkTreePath *path,
		    GtkTreeIter *iter,
		    gpointer user_data)
{
	paint_proxy_row (model, iter);

	return FALSE;
}

/* ------------------------------------------------------------------ */
/* The system folders first, in the order of the GroupWise client */

/* 0 for folders of the user; the Mailbox is first anyway (Evolution) */
static guint
system_folder_rank (GtkTreeModel *model,
		    GtkTreeIter *iter)
{
	gchar *full_name = NULL;
	guint flags = 0, rank = 0;

	gtk_tree_model_get (model, iter, COL_STRING_FULL_NAME, &full_name, COL_UINT_FLAGS, &flags, -1);
	if (full_name && !strchr (full_name, '/')) {
		switch (flags & CAMEL_FOLDER_TYPE_MASK) {
		case CAMEL_FOLDER_TYPE_SENT:
			rank = 1;
			break;
		case CAMEL_FOLDER_TYPE_DRAFTS:
			rank = 3;
			break;
		case CAMEL_FOLDER_TYPE_JUNK:
			rank = 4;
			break;
		case CAMEL_FOLDER_TYPE_TRASH:
			rank = 5;
			break;
		default:
			/* No Camel type: by the name the server gives them */
			if (g_ascii_strcasecmp (full_name, "Tasklist") == 0 || g_ascii_strcasecmp (full_name, "Checklist") == 0)
				rank = 2;
			else if (g_ascii_strcasecmp (full_name, "Cabinet") == 0)
				rank = 6;
			break;
		}
	}
	g_free (full_name);

	return rank;
}

/* Mailbox, Sent Items, Tasklist, Work In Progress, Junk Mail, Trash, Cabinet,
 * then the user's folders by name; -2: Evolution's order (other accounts,
 * or an order the user set) */
static gint
compare_folders_cb (EMFolderTreeModel *model,
		    const gchar *store_uid,
		    GtkTreeIter *a,
		    GtkTreeIter *b,
		    gpointer user_data)
{
	CamelStore *store = NULL;
	CamelProvider *provider;
	guint rank_a, rank_b;

	gtk_tree_model_get (GTK_TREE_MODEL (model), a, COL_OBJECT_CAMEL_STORE, &store, -1);
	provider = store ? camel_service_get_provider (CAMEL_SERVICE (store)) : NULL;
	g_clear_object (&store);
	if (!provider || g_strcmp0 (provider->protocol, "groupwise") != 0)
		return -2;

	rank_a = system_folder_rank (GTK_TREE_MODEL (model), a);
	rank_b = system_folder_rank (GTK_TREE_MODEL (model), b);
	if (rank_a == rank_b)
		return -2;
	if (!rank_a || !rank_b)
		return rank_a ? -1 : 1;

	return rank_a < rank_b ? -1 : 1;
}

static void
setup_folder_tree (void)
{
	static gboolean connected;
	EMFolderTreeModel *model;

	if (connected)
		return;
	connected = TRUE;

	model = em_folder_tree_model_get_default ();
	gtk_tree_model_foreach (GTK_TREE_MODEL (model), paint_existing_row, NULL);
	g_signal_connect (model, "row-changed", G_CALLBACK (folder_tree_row_changed_cb), NULL);
	g_signal_connect (model, "compare-folders", G_CALLBACK (compare_folders_cb), NULL);
	/* Accounts already in the list: sorted again (setting the same sort
	 * column again would not) */
	gtk_tree_sortable_set_sort_column_id (GTK_TREE_SORTABLE (model),
		GTK_TREE_SORTABLE_UNSORTED_SORT_COLUMN_ID, GTK_SORT_ASCENDING);
	gtk_tree_sortable_set_sort_column_id (GTK_TREE_SORTABLE (model),
		GTK_TREE_SORTABLE_DEFAULT_SORT_COLUMN_ID, GTK_SORT_ASCENDING);
}

/* What runs beside the views, once per session */
static void
start_services (EShellView *shell_view)
{
	EShell *shell = e_shell_backend_get_shell (e_shell_view_get_shell_backend (shell_view));
	ESourceRegistry *registry = e_shell_get_registry (shell);

	/* Signatures edited in Evolution go to GroupWise */
	e_groupwise_signature_sync_start (registry);
	/* The proxy accounts work with the server as the main account does */
	e_groupwise_proxy_options_start (registry);
	/* The port the server tells the events of the mailbox at: the firewall */
	e_groupwise_events_port_start (shell);
	/* What the events say about calendars and lists: refresh those */
	e_groupwise_calendar_events_start (shell);
	/* Files in Filr whose links have expired */
	e_groupwise_filr_cleanup_start (registry);
	/* The rules of the client's events, for accounts that want it */
	e_groupwise_rule_runner_start (registry);
	/* New meetings, tasks and memos go to the main account by default */
	e_groupwise_defaults_start (registry);
	/* Deleting an own meeting: what the answers do in GroupWise */
	e_groupwise_delete_dialog_start ();
	/* The properties of a mail folder: whom it is shared with */
	e_groupwise_share_tab_start ();
}

/* ------------------------------------------------------------------ */
/* The calendar view */

/* The calendar selected in the list when it can be shared, or is shared to
 * the user: a calendar the user made, not the Calendar itself */
static ESource *
ref_shareable_calendar (EShellView *shell_view)
{
	ESourceSelector *selector = NULL;
	ESource *source;
	gchar *role = NULL;

	g_object_get (e_shell_view_get_shell_sidebar (shell_view), "selector", &selector, NULL);
	source = selector ? e_source_selector_ref_primary_selection (selector) : NULL;
	g_clear_object (&selector);

	if (source && e_source_has_extension (source, E_SOURCE_EXTENSION_CALENDAR) &&
	    e_source_has_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER))
		role = e_source_groupwise_folder_dup_role (e_source_get_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER));
	if (g_strcmp0 (role, E_GW_SOURCE_ROLE_OWN) != 0 && g_strcmp0 (role, E_GW_SOURCE_ROLE_SHARED) != 0)
		g_clear_object (&source);
	g_free (role);

	return source;
}

static void
action_calendar_share_cb (EUIAction *action,
			  GVariant *parameter,
			  gpointer user_data)
{
	EShellView *shell_view = user_data;
	ESource *calendar = ref_shareable_calendar (shell_view);

	if (calendar) {
		e_groupwise_share_tab_run_for_calendar (shell_view, calendar);
		g_object_unref (calendar);
	}
}

/* The GroupWise account of the calendar selected in the list, when it is
 * the user's own (a proxy account shows the other user's calendars as its) */
static ESource *
ref_selected_own_collection (EShellView *shell_view)
{
	EShell *shell = e_shell_backend_get_shell (e_shell_view_get_shell_backend (shell_view));
	ESourceSelector *selector = NULL;
	ESource *source, *collection = NULL;

	g_object_get (e_shell_view_get_shell_sidebar (shell_view), "selector", &selector, NULL);
	source = selector ? e_source_selector_ref_primary_selection (selector) : NULL;
	g_clear_object (&selector);

	if (source && e_source_has_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER))
		collection = e_source_registry_find_extension (e_shell_get_registry (shell), source, E_SOURCE_EXTENSION_COLLECTION);
	if (collection) {
		gchar *proxy = e_groupwise_ui_dup_proxy (collection);

		if (proxy)
			g_clear_object (&collection);
		g_free (proxy);
	}
	g_clear_object (&source);

	return collection;
}

static void
action_calendar_add_proxy_cb (EUIAction *action,
			      GVariant *parameter,
			      gpointer user_data)
{
	EShellView *shell_view = user_data;
	ESource *collection = ref_selected_own_collection (shell_view);

	if (collection) {
		e_groupwise_proxy_calendar_add (shell_view, collection);
		g_object_unref (collection);
	}
}

/* The calendar view shown now (the one mapped among the views) */
static ECalendarView *
find_calendar_view (GtkWidget *widget)
{
	if (E_IS_CALENDAR_VIEW (widget) && gtk_widget_get_mapped (widget))
		return E_CALENDAR_VIEW (widget);
	if (GTK_IS_CONTAINER (widget)) {
		GList *children = gtk_container_get_children (GTK_CONTAINER (widget)), *link;
		ECalendarView *found = NULL;

		for (link = children; link && !found; link = g_list_next (link))
			found = find_calendar_view (link->data);
		g_list_free (children);
		return found;
	}

	return NULL;
}

/* The one selected event when it is a meeting the user received in an own
 * GroupWise calendar (not a proxy calendar): its item ID, the client and
 * the calendar; NULL otherwise */
static gchar *
dup_selected_received_event (EShellView *shell_view,
			     ECalClient **out_client,
			     ESource **out_calendar)
{
	ECalendarView *view = find_calendar_view (GTK_WIDGET (e_shell_view_get_shell_content (shell_view)));
	GSList *selected = view ? e_calendar_view_get_selected_events (view) : NULL;
	ECalendarViewSelectionData *sel = selected && !selected->next ? selected->data : NULL;
	ESource *source = sel && sel->client ? e_client_get_source (E_CLIENT (sel->client)) : NULL;
	gchar *id = NULL;

	if (source && sel->icalcomp && e_source_has_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER)) {
		gchar *role = e_source_groupwise_folder_dup_role (e_source_get_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER));
		gchar *origin = e_cal_util_component_dup_x_property (sel->icalcomp, "X-GW-SOURCE");

		if (g_strcmp0 (role, E_GW_SOURCE_ROLE_PROXY) != 0 && g_strcmp0 (origin, "received") == 0)
			id = e_cal_util_component_dup_x_property (sel->icalcomp, "X-GW-ITEM-ID");
		if (id && !*id)
			g_clear_pointer (&id, g_free);
		g_free (origin);
		g_free (role);
	}
	if (id && out_client)
		*out_client = g_object_ref (sel->client);
	if (id && out_calendar)
		*out_calendar = g_object_ref (source);
	g_slist_free_full (selected, e_calendar_view_selection_data_free);

	return id;
}

static void
action_event_delegate_cb (EUIAction *action,
			  GVariant *parameter,
			  gpointer user_data)
{
	EShellView *shell_view = user_data;
	ECalClient *client = NULL;
	ESource *calendar = NULL;
	gchar *id = dup_selected_received_event (shell_view, &client, &calendar);

	if (id)
		e_groupwise_invitation_delegate_event (shell_view, shell_view_get_registry (shell_view), calendar, id, client);
	g_free (id);
	g_clear_object (&client);
	g_clear_object (&calendar);
}

static void
calendar_update_actions_cb (EShellView *shell_view,
			    gpointer user_data)
{
	EUIActionGroup *action_group = e_ui_manager_get_action_group (e_shell_view_get_ui_manager (shell_view), "calendars");
	ESource *calendar = ref_shareable_calendar (shell_view);

	set_visible (action_group, CALENDAR_SHARE_ACTION, calendar != NULL);
	set_visible (action_group, CALENDAR_RENAME_ACTION, selected_source_is_renamable (shell_view));
	g_clear_object (&calendar);
	calendar = ref_selected_own_collection (shell_view);
	set_visible (action_group, CALENDAR_PROXY_ACTION, calendar != NULL);
	g_clear_object (&calendar);
	{
		gchar *id = dup_selected_received_event (shell_view, NULL, NULL);

		set_visible (action_group, EVENT_DELEGATE_ACTION, id != NULL);
		g_free (id);
	}
}

/* ------------------------------------------------------------------ */
/* Renaming a calendar or address book */

/* Evolution offers "Rename" for no source of an account. The GroupWise
 * calendars and address books that can be deleted on the server can be
 * renamed there as well: the collection backend writes the new name. */
static gboolean
selected_source_is_renamable (EShellView *shell_view)
{
	ESourceSelector *selector = NULL;
	ESource *source;
	gboolean renamable;

	g_object_get (e_shell_view_get_shell_sidebar (shell_view), "selector", &selector, NULL);
	source = selector ? e_source_selector_ref_primary_selection (selector) : NULL;
	g_clear_object (&selector);

	renamable = source && e_source_has_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER) &&
		e_source_get_remote_deletable (source);
	g_clear_object (&source);

	return renamable;
}

static void
action_source_rename_cb (EUIAction *action,
			 GVariant *parameter,
			 gpointer user_data)
{
	EShellView *shell_view = user_data;
	ESourceSelector *selector = NULL;

	g_object_get (e_shell_view_get_shell_sidebar (shell_view), "selector", &selector, NULL);
	if (selector && selected_source_is_renamable (shell_view))
		e_source_selector_edit_primary_selection (selector);
	g_clear_object (&selector);
}

/* ------------------------------------------------------------------ */
/* The contacts view */

/* The personal GroupWise address book selected in the list (the system
 * address book is none of the user's) */
static ESource *
ref_shareable_book (EShellView *shell_view)
{
	ESourceSelector *selector = NULL;
	ESource *source;
	gchar *id = NULL;

	g_object_get (e_shell_view_get_shell_sidebar (shell_view), "selector", &selector, NULL);
	source = selector ? e_source_selector_ref_primary_selection (selector) : NULL;
	g_clear_object (&selector);

	if (source && e_source_has_extension (source, E_SOURCE_EXTENSION_ADDRESS_BOOK) &&
	    e_source_has_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER))
		id = e_source_groupwise_folder_dup_id (e_source_get_extension (source, E_SOURCE_EXTENSION_GROUPWISE_FOLDER));
	/* BASE@53; the system address book is …@52 */
	if (!id || !g_str_has_suffix (id, "@53"))
		g_clear_object (&source);
	g_free (id);

	return source;
}

static void
action_book_share_cb (EUIAction *action,
		      GVariant *parameter,
		      gpointer user_data)
{
	EShellView *shell_view = user_data;
	ESource *book = ref_shareable_book (shell_view);

	if (book) {
		e_groupwise_share_tab_run_for_book (shell_view, book);
		g_object_unref (book);
	}
}

static void
book_update_actions_cb (EShellView *shell_view,
			gpointer user_data)
{
	EUIActionGroup *action_group = e_ui_manager_get_action_group (e_shell_view_get_ui_manager (shell_view), "contacts");
	ESource *book = ref_shareable_book (shell_view);

	set_visible (action_group, BOOK_SHARE_ACTION, book != NULL);
	set_visible (action_group, BOOK_RENAME_ACTION, selected_source_is_renamable (shell_view));
	g_clear_object (&book);
}

static void
setup_contacts_view (EShellView *shell_view)
{
	static const gchar *eui =
		"<eui>"
		  "<menu id='address-book-popup' is-popup='true'>"
		    "<placeholder id='address-book-popup-actions'>"
		      "<item action='" BOOK_RENAME_ACTION "'/>"
		      "<item action='" BOOK_SHARE_ACTION "'/>"
		    "</placeholder>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry entries[] = {
		{ BOOK_SHARE_ACTION,
		  NULL,
		  N_("S_haring…"),
		  NULL,
		  N_("Share the address book with other GroupWise users, or see who shares it"),
		  action_book_share_cb, NULL, NULL, NULL },
		{ BOOK_RENAME_ACTION,
		  NULL,
		  N_("_Rename…"),
		  NULL,
		  N_("Rename the address book, in GroupWise as well"),
		  action_source_rename_cb, NULL, NULL, NULL }
	};

	e_ui_manager_add_actions_with_eui_data (e_shell_view_get_ui_manager (shell_view), "contacts", GETTEXT_PACKAGE,
		entries, G_N_ELEMENTS (entries), shell_view, eui);
	g_signal_connect (shell_view, "update-actions", G_CALLBACK (book_update_actions_cb), NULL);
}

static void
setup_calendar_view (EShellView *shell_view)
{
	static const gchar *eui =
		"<eui>"
		  "<menu id='calendar-popup' is-popup='true'>"
		    "<placeholder id='calendar-popup-actions'>"
		      "<item action='" CALENDAR_RENAME_ACTION "'/>"
		      "<item action='" CALENDAR_SHARE_ACTION "'/>"
		      "<item action='" CALENDAR_PROXY_ACTION "'/>"
		    "</placeholder>"
		  "</menu>"
		  "<menu id='calendar-event-popup' is-popup='true'>"
		    "<item action='" EVENT_DELEGATE_ACTION "'/>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry entries[] = {
		{ CALENDAR_PROXY_ACTION,
		  NULL,
		  N_("Add Pro_xy Calendar…"),
		  NULL,
		  N_("Show the calendar of a user who granted you proxy rights below this account"),
		  action_calendar_add_proxy_cb, NULL, NULL, NULL },
		{ CALENDAR_SHARE_ACTION,
		  NULL,
		  N_("S_haring…"),
		  NULL,
		  N_("Share the calendar with other GroupWise users, or see who shares it"),
		  action_calendar_share_cb, NULL, NULL, NULL },
		{ EVENT_DELEGATE_ACTION,
		  NULL,
		  N_("De_legate and Delete…"),
		  NULL,
		  N_("Pass the meeting on to others, who are invited in your place, and delete it"),
		  action_event_delegate_cb, NULL, NULL, NULL },
		{ CALENDAR_RENAME_ACTION,
		  NULL,
		  N_("_Rename…"),
		  NULL,
		  N_("Rename the calendar, in GroupWise as well"),
		  action_source_rename_cb, NULL, NULL, NULL }
	};

	/* Entries of Evolution a series shows, where Evolution's catalogue
	 * has no translation for them (3.56 has none into German) */
	static const struct {
		const gchar *action, *label;
	} untranslated[] = {
		{ "event-delete-occurrence", N_("Delete This _Occurrence…") },
		{ "event-delete-occurrence-all", N_("Delete All Occ_urrences…") }
	};
	guint ii;

	e_ui_manager_add_actions_with_eui_data (e_shell_view_get_ui_manager (shell_view), "calendars", GETTEXT_PACKAGE,
		entries, G_N_ELEMENTS (entries), shell_view, eui);
	g_signal_connect (shell_view, "update-actions", G_CALLBACK (calendar_update_actions_cb), NULL);
	move_item_after (e_shell_view_get_ui_manager (shell_view), "calendar-event-popup", EVENT_DELEGATE_ACTION, "event-delegate");

	for (ii = 0; ii < G_N_ELEMENTS (untranslated); ii++) {
		EUIAction *action = e_ui_manager_get_action (e_shell_view_get_ui_manager (shell_view), untranslated[ii].action);
		const gchar *theirs = g_dgettext ("evolution", untranslated[ii].label);

		if (action && theirs == untranslated[ii].label && _(untranslated[ii].label) != untranslated[ii].label)
			e_ui_action_set_label (action, _(untranslated[ii].label));
	}
}

static void
e_groupwise_mail_ui_constructed (GObject *object)
{
	static const gchar *eui =
		"<eui>"
		  "<menu id='main-menu'>"
		    "<submenu action='edit-menu'>"
		      "<placeholder id='edit-actions'>"
			"<item action='" RESTORE_ACTION "'/>"
		      "</placeholder>"
		    "</submenu>"
		  "</menu>"
		  "<menu id='mail-message-popup' is-popup='true'>"
		    "<item action='" ACCEPT_ACTION "'/>"
		    "<item action='" TENTATIVE_ACTION "'/>"
		    "<item action='" DECLINE_ACTION "'/>"
		    "<item action='" DECLINE_MESSAGE_ACTION "'/>"
		    "<item action='" DELEGATE_ACTION "'/>"
		    "<item action='" RESTORE_ACTION "'/>"
		    "<separator/>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry entries[] = {
		{ RESTORE_ACTION,
		  "edit-undo",
		  N_("_Restore"),
		  NULL,
		  N_("Put the selected messages back into the folders they were deleted from"),
		  action_restore_cb, NULL, NULL, NULL },
		{ ACCEPT_ACTION,
		  "emblem-ok",
		  N_("_Accept"),
		  NULL,
		  N_("Accept the selected appointments, tasks and notes, as the organizer suggested them (busy, free …)"),
		  action_accept_cb, NULL, NULL, NULL },
		{ TENTATIVE_ACTION,
		  NULL,
		  N_("Accept _Tentatively"),
		  NULL,
		  N_("Accept the selected appointments tentatively"),
		  action_tentative_cb, NULL, NULL, NULL },
		{ DECLINE_ACTION,
		  "process-stop",
		  N_("_Decline"),
		  NULL,
		  N_("Decline the selected appointments, tasks and notes"),
		  action_decline_cb, NULL, NULL, NULL },
		{ DECLINE_MESSAGE_ACTION,
		  NULL,
		  N_("Decline with _Message…"),
		  NULL,
		  N_("Decline the selected appointments, tasks and notes and tell the organizer why"),
		  action_decline_message_cb, NULL, NULL, NULL },
		{ DELEGATE_ACTION,
		  NULL,
		  N_("De_legate and Delete…"),
		  NULL,
		  N_("Pass the selected appointments, tasks and notes on to others, who are invited in your place, and delete them"),
		  action_delegate_cb, NULL, NULL, NULL }
	};

	static const gchar *more_eui =
		"<eui>"
		  "<menu id='mail-folder-popup' is-popup='true'>"
		    "<placeholder id='mail-folder-popup-actions'>"
		      "<item action='" SETTINGS_ACTION "'/>"
		      "<item action='" OFFLINE_PREP_ACTION "'/>"
		    "</placeholder>"
		    "<item action='" SHARE_ACTION "'/>"
		  "</menu>"
		  "<menu id='main-menu'>"
		    "<submenu action='file-menu'>"
		      "<placeholder id='long-running-actions'>"
			"<item action='" OFFLINE_PREP_ACTION "'/>"
		      "</placeholder>"
		    "</submenu>"
		  "</menu>"
		  "<menu id='mail-message-popup' is-popup='true'>"
		    "<submenu action='" JUNK_MENU "'>"
		      "<item action='" TRUST_ACTION "'/>"
		      "<item action='" JUNK_ACTION "'/>"
		      "<item action='" BLOCK_ACTION "'/>"
		      "<separator/>"
		      "<item action='" JUNK_SETTINGS_ACTION "'/>"
		    "</submenu>"
		    "<item action='mail-add-sender'/>"
		    "<separator/>"
		    "<item action='" STATUS_ACTION "'/>"
		    "<item action='" RESEND_ACTION "'/>"
		    "<item action='" RETRACT_ACTION "'/>"
		  "</menu>"
		  "<menu id='main-menu'>"
		    "<placeholder id='custom-menus'>"
		      "<submenu action='mail-message-menu'>"
			"<separator/>"
			"<item action='" STATUS_ACTION "'/>"
			"<item action='" RESEND_ACTION "'/>"
			"<item action='" RETRACT_ACTION "'/>"
		      "</submenu>"
		    "</placeholder>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry more_entries[] = {
		{ SETTINGS_ACTION,
		  "preferences-system",
		  N_("GroupWise _Settings…"),
		  NULL,
		  N_("Settings the GroupWise server keeps for the account: junk mail handling and more"),
		  action_settings_cb, NULL, NULL, NULL },
		{ OFFLINE_PREP_ACTION,
		  "network-offline",
		  N_("Prepare for _Offline Work…"),
		  NULL,
		  N_("Download the recent messages and synchronize the calendars and address books of the GroupWise account, to work without the server"),
		  action_offline_prep_cb, NULL, NULL, NULL },
		{ SHARE_ACTION,
		  NULL,
		  N_("S_haring…"),
		  NULL,
		  N_("Share the folder with other GroupWise users, or see who shares it"),
		  action_share_cb, NULL, NULL, NULL },
		{ JUNK_MENU, NULL, N_("GroupWise _Junk Mail"), NULL, NULL, NULL, NULL, NULL, NULL },
		{ JUNK_SETTINGS_ACTION,
		  NULL,
		  N_("Junk Mail _Settings…"),
		  NULL,
		  N_("The junk mail handling of GroupWise: settings and lists"),
		  action_junk_settings_cb, NULL, NULL, NULL },
		{ JUNK_ACTION,
		  NULL,
		  N_("_Junk the Sender…"),
		  NULL,
		  N_("Put the sender or the sender's domain onto the junk list of GroupWise"),
		  action_junk_cb, NULL, NULL, NULL },
		{ BLOCK_ACTION,
		  NULL,
		  N_("_Block the Sender…"),
		  NULL,
		  N_("Put the sender or the sender's domain onto the block list of GroupWise"),
		  action_block_cb, NULL, NULL, NULL },
		{ TRUST_ACTION,
		  NULL,
		  N_("_Trust the Sender…"),
		  NULL,
		  N_("Put the sender or the sender's domain onto the trust list of GroupWise"),
		  action_trust_cb, NULL, NULL, NULL },
		{ STATUS_ACTION,
		  "document-properties",
		  N_("Delivery _Status…"),
		  NULL,
		  N_("What happened to the message at each recipient: delivered, opened, deleted …"),
		  action_status_cb, NULL, NULL, NULL },
		{ RESEND_ACTION,
		  "mail-send",
		  N_("Resen_d…"),
		  NULL,
		  N_("Open the message to change it and send it anew; sending asks whether the original is retracted"),
		  action_resend_cb, NULL, NULL, NULL },
		{ RETRACT_ACTION,
		  NULL,
		  N_("Re_tract…"),
		  NULL,
		  N_("Take the selected messages back from the recipients' mailboxes"),
		  action_retract_cb, NULL, NULL, NULL }
	};

	/* Merged after the menus above are put in order */
	static const gchar *share_eui =
		"<eui>"
		  "<menu id='main-menu'>"
		    "<placeholder id='custom-menus'>"
		      "<submenu action='mail-message-menu'>"
			"<item action='" ACCEPT_SHARE_ACTION "'/>"
		      "</submenu>"
		    "</placeholder>"
		  "</menu>"
		"</eui>";

	static const gchar *purge_eui =
		"<eui>"
		  "<menu id='mail-message-popup' is-popup='true'>"
		    "<item action='" PURGE_ACTION "'/>"
		  "</menu>"
		  "<menu id='main-menu'>"
		    "<submenu action='edit-menu'>"
		      "<placeholder id='edit-actions'>"
			"<item action='" PURGE_ACTION "'/>"
		      "</placeholder>"
		    "</submenu>"
		  "</menu>"
		"</eui>";

	static const EUIActionEntry purge_entries[] = {
		{ PURGE_ACTION,
		  "edit-delete",
		  N_("Delete and _Purge…"),
		  "<Shift>Delete",
		  N_("Remove the selected messages from every folder at once, without the Trash"),
		  action_purge_cb, NULL, NULL, NULL }
	};

	static const EUIActionEntry share_entries[] = {
		{ ACCEPT_SHARE_ACTION,
		  "folder-new",
		  N_("Install Shared _Folder…"),
		  NULL,
		  N_("Accept the folder this notification offers: it is added to the folder list"),
		  action_accept_share_cb, NULL, NULL, NULL }
	};

	EShellView *shell_view;
	EShellViewClass *shell_view_class;

	G_OBJECT_CLASS (e_groupwise_mail_ui_parent_class)->constructed (object);

	shell_view = E_SHELL_VIEW (e_extension_get_extensible (E_EXTENSION (object)));
	shell_view_class = E_SHELL_VIEW_GET_CLASS (shell_view);
	/* With whichever view Evolution starts (the mail view may come much
	 * later, or never) */
	start_services (shell_view);
	register_new_items (E_SHELL_WINDOW (e_shell_view_get_shell_window (shell_view)));

	if (shell_view_class && g_strcmp0 (shell_view_class->ui_manager_id, "org.gnome.evolution.calendars") == 0)
		setup_calendar_view (shell_view);
	if (shell_view_class && g_strcmp0 (shell_view_class->ui_manager_id, "org.gnome.evolution.contacts") == 0)
		setup_contacts_view (shell_view);
	if (!shell_view_class || g_strcmp0 (shell_view_class->ui_manager_id, "org.gnome.evolution.mail") != 0)
		return;

	e_ui_manager_add_actions_with_eui_data (e_shell_view_get_ui_manager (shell_view), "mail", GETTEXT_PACKAGE,
		entries, G_N_ELEMENTS (entries), shell_view, eui);
	move_top_items (e_shell_view_get_ui_manager (shell_view));

	e_ui_manager_add_actions_with_eui_data (e_shell_view_get_ui_manager (shell_view), "mail", GETTEXT_PACKAGE,
		more_entries, G_N_ELEMENTS (more_entries), shell_view, more_eui);
	move_junk_menu (e_shell_view_get_ui_manager (shell_view));
	move_share_item (e_shell_view_get_ui_manager (shell_view));

	e_ui_manager_add_actions_with_eui_data (e_shell_view_get_ui_manager (shell_view), "mail", GETTEXT_PACKAGE,
		share_entries, G_N_ELEMENTS (share_entries), shell_view, share_eui);

	e_ui_manager_add_actions_with_eui_data (e_shell_view_get_ui_manager (shell_view), "mail", GETTEXT_PACKAGE,
		purge_entries, G_N_ELEMENTS (purge_entries), shell_view, purge_eui);
	move_item_after (e_shell_view_get_ui_manager (shell_view), "mail-message-popup", PURGE_ACTION, "mail-undelete");
	{
		EUIAction *purge = e_ui_manager_get_action (e_shell_view_get_ui_manager (shell_view), PURGE_ACTION);

		if (purge)
			e_ui_action_add_secondary_accel (purge, "<Shift>KP_Delete");
	}

	g_signal_connect (shell_view, "update-actions", G_CALLBACK (update_actions_cb), NULL);
	setup_folder_tree ();
}

static void
e_groupwise_mail_ui_class_init (EGroupwiseMailUIClass *class)
{
	G_OBJECT_CLASS (class)->constructed = e_groupwise_mail_ui_constructed;
	E_EXTENSION_CLASS (class)->extensible_type = E_TYPE_SHELL_VIEW;
}

static void
e_groupwise_mail_ui_class_finalize (EGroupwiseMailUIClass *class)
{
}

static void
e_groupwise_mail_ui_init (EGroupwiseMailUI *extension)
{
}

void
e_groupwise_mail_ui_type_register (GTypeModule *type_module)
{
	e_groupwise_mail_ui_register_type (type_module);
}
