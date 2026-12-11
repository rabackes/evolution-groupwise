/*
 * e-groupwise-invitation.c: answering invitations from the message list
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
 * The GroupWise client accepts or declines an appointment, task or note
 * right from the context menu of the item list, without opening it. The
 * same here: acceptRequest or declineRequest for each selected item, with
 * the availability the organizer suggested (or Tentative); declining can
 * take a message to the organizer, the comment the GroupWise client asks
 * for with "Decline with Options". The POA does the
 * rest, as for the client: it tells the organizer (by iTIP for Internet
 * invitations), puts an accepted item into the calendar and takes the item
 * out of the Mailbox.
 */

#include <glib/gi18n-lib.h>

#include <e-util/e-util.h>
#include <shell/e-shell-content.h>
#include <shell/e-shell-view.h>
#include <shell/e-shell-window.h>

#include "e-gw-connection.h"
#include "e-gw-xml.h"

#include "e-groupwise-invitation.h"
#include "e-groupwise-ui-utils.h"

/* The user tag the provider puts on such messages
 * (CAMEL_GROUPWISE_INVITATION_TAG): "Appointment", "Task" or "Note" */
#define INVITATION_TAG "groupwise-invitation"

typedef struct {
	EShellView *shell_view;
	ESourceRegistry *registry;
	ESource *account;
	CamelFolder *folder;
	GPtrArray *uids;	/* the invitations among the selected messages */
	EGroupwiseInvitationAnswer answer;
	gchar *comment;		/* to the organizer; NULL: none */
	gchar **delegates;	/* the e-mail addresses to delegate to */
	ECalClient *client;	/* (from the calendar) refreshed afterwards */
} AnswerData;

static void
answer_data_free (gpointer ptr)
{
	AnswerData *data = ptr;

	g_clear_object (&data->shell_view);
	g_clear_object (&data->registry);
	g_clear_object (&data->account);
	g_clear_object (&data->folder);
	g_clear_pointer (&data->uids, g_ptr_array_unref);
	g_free (data->comment);
	g_strfreev (data->delegates);
	g_clear_object (&data->client);
	g_free (data);
}

gboolean
e_groupwise_invitation_is (CamelFolder *folder,
			   const gchar *uid,
			   gboolean *out_appointment)
{
	CamelMessageInfo *info;
	const gchar *type;
	gboolean is = FALSE, appointment = FALSE;

	info = folder && uid ? camel_folder_get_message_info (folder, uid) : NULL;
	type = info ? camel_message_info_get_user_tag (info, INVITATION_TAG) : NULL;
	if (type && *type) {
		is = TRUE;
		appointment = g_strcmp0 (type, "Appointment") == 0;
	}
	g_clear_object (&info);

	if (out_appointment)
		*out_appointment = appointment;

	return is;
}

/* The availability the organizer suggested ("Show as"): Busy without one */
static gchar *
dup_accept_level (EGwConnection *cnc,
		  const gchar *id,
		  GCancellable *cancellable)
{
	EGwResponse *response = e_gw_connection_get_item_sync (cnc, id, "acceptLevel", cancellable, NULL);
	gchar *level = response ? e_gw_xml_dup_text (e_gw_response_get_node (response), "item/acceptLevel") : NULL;

	if (response)
		e_gw_response_free (response);
	if (level && !*level)
		g_clear_pointer (&level, g_free);

	return level;
}

static void
answer_thread (GTask *task,
	       gpointer source_object,
	       gpointer task_data,
	       GCancellable *cancellable)
{
	AnswerData *data = task_data;
	EGwConnection *cnc;
	GError *error = NULL;
	guint ii;

	cnc = e_groupwise_ui_connect_items_sync (data->registry, data->account, cancellable, &error);
	for (ii = 0; cnc && ii < data->uids->len && !error; ii++) {
		const gchar *id = data->uids->pdata[ii];

		if (data->answer == E_GROUPWISE_INVITATION_DECLINE) {
			e_gw_connection_decline_sync (cnc, id, data->comment, cancellable, &error);
		} else if (data->answer == E_GROUPWISE_INVITATION_DELEGATE) {
			/* As the GroupWise client: delegated, the item is deleted
			 * (it cannot be delegated twice) */
			if (e_gw_connection_delegate_sync (cnc, id, data->comment,
				(const gchar * const *) data->delegates, cancellable, &error))
				e_gw_connection_remove_item_sync (cnc, id, cancellable, &error);
		} else {
			gchar *level = data->answer == E_GROUPWISE_INVITATION_TENTATIVE ? g_strdup ("Tentative") :
				dup_accept_level (cnc, id, cancellable);

			e_gw_connection_accept_sync (cnc, id, level, NULL, cancellable, &error);
			g_free (level);
		}
	}
	g_clear_object (&cnc);

	if (error)
		g_task_return_error (task, error);
	else
		g_task_return_boolean (task, TRUE);
}

static void
answer_done_cb (GObject *source_object,
		GAsyncResult *result,
		gpointer user_data)
{
	AnswerData *data = g_task_get_task_data (G_TASK (result));
	GError *error = NULL;

	if (!g_task_propagate_boolean (G_TASK (result), &error) &&
	    !g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
		e_alert_submit (E_ALERT_SINK (e_shell_view_get_shell_content (data->shell_view)), "mail:async-error",
			data->answer == E_GROUPWISE_INVITATION_DECLINE ? _("declining the invitation") :
			data->answer == E_GROUPWISE_INVITATION_DELEGATE ? _("delegating the invitation") :
			_("accepting the invitation"), error ? error->message : "", NULL);
	}
	g_clear_error (&error);

	/* Answered, the item leaves the Mailbox (also after an error: the
	 * items answered before it) */
	if (data->folder)
		camel_folder_refresh_info (data->folder, G_PRIORITY_DEFAULT, NULL, NULL, NULL);
	if (data->client)
		e_client_refresh (E_CLIENT (data->client), NULL, NULL, NULL);
}

/* The message to the organizer: NULL when the user cancels */
static gchar *
ask_message (GtkWindow *parent,
	     guint count)
{
	GtkWidget *dialog, *content, *label, *scrolled, *text_view;
	GtkTextBuffer *buffer;
	GtkTextIter start, end;
	gchar *message = NULL;

	dialog = gtk_dialog_new_with_buttons (_("Decline with Message"), parent,
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		_("_Decline"), GTK_RESPONSE_OK,
		NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
	gtk_window_set_default_size (GTK_WINDOW (dialog), 420, 220);

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
	gtk_container_set_border_width (GTK_CONTAINER (content), 12);
	gtk_box_set_spacing (GTK_BOX (content), 6);

	label = gtk_label_new_with_mnemonic (g_dngettext (GETTEXT_PACKAGE,
		"_Message to the organizer, why you decline:",
		"_Message to the organizers, why you decline:", count));
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (content), label, FALSE, FALSE, 0);

	scrolled = gtk_scrolled_window_new (NULL, NULL);
	gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scrolled), GTK_SHADOW_IN);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_box_pack_start (GTK_BOX (content), scrolled, TRUE, TRUE, 0);

	text_view = gtk_text_view_new ();
	gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (text_view), GTK_WRAP_WORD_CHAR);
	gtk_container_add (GTK_CONTAINER (scrolled), text_view);
	gtk_label_set_mnemonic_widget (GTK_LABEL (label), text_view);

	gtk_widget_show_all (content);
	gtk_widget_grab_focus (text_view);

	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (text_view));
		gtk_text_buffer_get_bounds (buffer, &start, &end);
		message = g_strstrip (gtk_text_buffer_get_text (buffer, &start, &end, FALSE));
	}
	gtk_widget_destroy (dialog);

	return message;
}

/* Whom to delegate to, and a comment to the organizer (*out_comment, NULL
 * for none); NULL when the user cancels */
static gchar **
ask_delegates (EShellView *shell_view,
	       gchar **out_comment)
{
	EShell *shell = e_shell_backend_get_shell (e_shell_view_get_shell_backend (shell_view));
	ENameSelector *name_selector = e_name_selector_new (e_shell_get_client_cache (shell));
	ENameSelectorModel *model = e_name_selector_peek_model (name_selector);
	GtkWidget *dialog, *content, *grid, *label, *entry, *button, *scrolled, *text_view;
	GtkTextBuffer *buffer;
	GtkTextIter start, end;
	gchar **delegates = NULL;

	*out_comment = NULL;
	e_name_selector_model_add_section (model, "Delegates", _("Delegate To"), NULL);

	dialog = gtk_dialog_new_with_buttons (_("Delegate"), GTK_WINDOW (e_shell_view_get_shell_window (shell_view)),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT | GTK_DIALOG_USE_HEADER_BAR,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		_("De_legate"), GTK_RESPONSE_OK,
		NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);
	gtk_window_set_default_size (GTK_WINDOW (dialog), 460, 260);

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
	gtk_container_set_border_width (GTK_CONTAINER (content), 12);
	gtk_box_set_spacing (GTK_BOX (content), 6);

	label = gtk_label_new (_("The delegates are invited in your place; the organizer is told. Then the item "
		"is deleted from your Mailbox."));
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 56);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (content), label, FALSE, FALSE, 0);

	grid = gtk_grid_new ();
	gtk_grid_set_column_spacing (GTK_GRID (grid), 6);
	gtk_box_pack_start (GTK_BOX (content), grid, FALSE, FALSE, 0);
	button = gtk_button_new_with_mnemonic (_("_Delegates:"));
	gtk_grid_attach (GTK_GRID (grid), button, 0, 0, 1, 1);
	entry = GTK_WIDGET (e_name_selector_peek_section_entry (name_selector, "Delegates"));
	gtk_widget_set_hexpand (entry, TRUE);
	gtk_grid_attach (GTK_GRID (grid), entry, 1, 0, 1, 1);
	/* The button is passed on as the parent of Evolution's selector */
	g_signal_connect_swapped (button, "clicked", G_CALLBACK (e_name_selector_show_dialog), name_selector);
	/* Evolution's selector only hides itself when its user says so */
	g_signal_connect (e_name_selector_peek_dialog (name_selector), "response", G_CALLBACK (gtk_widget_hide), NULL);

	label = gtk_label_new_with_mnemonic (_("_Comment to the organizer:"));
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_widget_set_margin_top (label, 6);
	gtk_box_pack_start (GTK_BOX (content), label, FALSE, FALSE, 0);

	scrolled = gtk_scrolled_window_new (NULL, NULL);
	gtk_scrolled_window_set_shadow_type (GTK_SCROLLED_WINDOW (scrolled), GTK_SHADOW_IN);
	gtk_scrolled_window_set_policy (GTK_SCROLLED_WINDOW (scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
	gtk_box_pack_start (GTK_BOX (content), scrolled, TRUE, TRUE, 0);
	text_view = gtk_text_view_new ();
	gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (text_view), GTK_WRAP_WORD_CHAR);
	gtk_container_add (GTK_CONTAINER (scrolled), text_view);
	gtk_label_set_mnemonic_widget (GTK_LABEL (label), text_view);

	gtk_widget_show_all (content);
	gtk_widget_grab_focus (entry);

	while (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		EDestinationStore *store = e_name_selector_entry_peek_destination_store (E_NAME_SELECTOR_ENTRY (entry));
		GList *destinations = e_destination_store_list_destinations (store), *link;
		GPtrArray *emails = g_ptr_array_new ();

		for (link = destinations; link; link = g_list_next (link)) {
			const GList *member;

			/* A contact list stands for its members */
			if (e_destination_is_evolution_list (link->data)) {
				for (member = e_destination_list_get_dests (link->data); member; member = g_list_next (member)) {
					const gchar *email = e_destination_get_email (member->data);

					if (email && *email)
						g_ptr_array_add (emails, g_strdup (email));
				}
			} else {
				const gchar *email = e_destination_get_email (link->data);

				if (email && *email)
					g_ptr_array_add (emails, g_strdup (email));
			}
		}
		g_list_free (destinations);

		if (emails->len) {
			g_ptr_array_add (emails, NULL);
			delegates = (gchar **) g_ptr_array_free (emails, FALSE);
			buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (text_view));
			gtk_text_buffer_get_bounds (buffer, &start, &end);
			*out_comment = g_strstrip (gtk_text_buffer_get_text (buffer, &start, &end, FALSE));
			if (!**out_comment)
				g_clear_pointer (out_comment, g_free);
			break;
		}
		g_ptr_array_free (emails, TRUE);
		gtk_widget_grab_focus (entry);
	}

	gtk_widget_destroy (dialog);
	g_object_unref (name_selector);

	return delegates;
}

void
e_groupwise_invitation_answer (EShellView *shell_view,
			       ESourceRegistry *registry,
			       ESource *account,
			       CamelFolder *folder,
			       GPtrArray *uids,
			       EGroupwiseInvitationAnswer answer)
{
	AnswerData *data;
	GTask *task;
	guint ii;

	g_return_if_fail (E_IS_SHELL_VIEW (shell_view));
	g_return_if_fail (E_IS_SOURCE (account));
	g_return_if_fail (CAMEL_IS_FOLDER (folder));
	g_return_if_fail (uids != NULL);

	data = g_new0 (AnswerData, 1);
	data->uids = g_ptr_array_new_with_free_func (g_free);
	for (ii = 0; ii < uids->len; ii++) {
		gboolean appointment = FALSE;

		/* Only appointments know Tentative */
		if (e_groupwise_invitation_is (folder, uids->pdata[ii], &appointment) &&
		    (appointment || answer != E_GROUPWISE_INVITATION_TENTATIVE))
			g_ptr_array_add (data->uids, g_strdup (uids->pdata[ii]));
	}
	if (!data->uids->len) {
		answer_data_free (data);
		return;
	}

	if (answer == E_GROUPWISE_INVITATION_DECLINE_WITH_MESSAGE) {
		data->comment = ask_message (GTK_WINDOW (e_shell_view_get_shell_window (shell_view)), data->uids->len);
		if (!data->comment) {
			answer_data_free (data);
			return;
		}
		/* An empty message is a plain decline */
		if (!*data->comment)
			g_clear_pointer (&data->comment, g_free);
		answer = E_GROUPWISE_INVITATION_DECLINE;
	}

	if (answer == E_GROUPWISE_INVITATION_DELEGATE) {
		data->delegates = ask_delegates (shell_view, &data->comment);
		if (!data->delegates) {
			answer_data_free (data);
			return;
		}
	}

	data->shell_view = g_object_ref (shell_view);
	data->registry = g_object_ref (registry);
	data->account = g_object_ref (account);
	data->folder = g_object_ref (folder);
	data->answer = answer;

	task = g_task_new (NULL, NULL, answer_done_cb, NULL);
	g_task_set_task_data (task, data, answer_data_free);
	g_task_run_in_thread (task, answer_thread);
	g_object_unref (task);
}

void
e_groupwise_invitation_delegate_event (EShellView *shell_view,
				       ESourceRegistry *registry,
				       ESource *calendar,
				       const gchar *item_id,
				       ECalClient *client)
{
	AnswerData *data;
	GTask *task;

	g_return_if_fail (E_IS_SHELL_VIEW (shell_view));
	g_return_if_fail (E_IS_SOURCE (calendar));
	g_return_if_fail (item_id != NULL);

	data = g_new0 (AnswerData, 1);
	data->uids = g_ptr_array_new_with_free_func (g_free);
	g_ptr_array_add (data->uids, g_strdup (item_id));
	data->delegates = ask_delegates (shell_view, &data->comment);
	if (!data->delegates) {
		answer_data_free (data);
		return;
	}

	data->shell_view = g_object_ref (shell_view);
	data->registry = g_object_ref (registry);
	/* (the connection finds the account through the collection) */
	data->account = g_object_ref (calendar);
	data->client = client ? g_object_ref (client) : NULL;
	data->answer = E_GROUPWISE_INVITATION_DELEGATE;

	task = g_task_new (NULL, NULL, answer_done_cb, NULL);
	g_task_set_task_data (task, data, answer_data_free);
	g_task_run_in_thread (task, answer_thread);
	g_object_unref (task);
}
