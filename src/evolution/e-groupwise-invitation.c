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
 * the availability the organizer suggested (or Tentative). The POA does the
 * rest, as for the client: it tells the organizer (by iTIP for Internet
 * invitations), puts an accepted item into the calendar and takes the item
 * out of the Mailbox.
 */

#include <glib/gi18n-lib.h>

#include <e-util/e-util.h>
#include <shell/e-shell-content.h>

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
			e_gw_connection_decline_sync (cnc, id, NULL, cancellable, &error);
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
			_("accepting the invitation"), error ? error->message : "", NULL);
	}
	g_clear_error (&error);

	/* Answered, the item leaves the Mailbox (also after an error: the
	 * items answered before it) */
	camel_folder_refresh_info (data->folder, G_PRIORITY_DEFAULT, NULL, NULL, NULL);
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
