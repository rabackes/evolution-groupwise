/*
 * e-groupwise-invitation.h: answering invitations from the message list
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

#ifndef E_GROUPWISE_INVITATION_H
#define E_GROUPWISE_INVITATION_H

#include <camel/camel.h>
#include <shell/e-shell-view.h>
#include <libecal/libecal.h>

G_BEGIN_DECLS

typedef enum {
	E_GROUPWISE_INVITATION_ACCEPT,
	E_GROUPWISE_INVITATION_TENTATIVE,
	E_GROUPWISE_INVITATION_DECLINE,
	E_GROUPWISE_INVITATION_DECLINE_WITH_MESSAGE,	/* asks for a message to the organizer first */
	E_GROUPWISE_INVITATION_DELEGATE			/* asks for the delegates and a comment first */
} EGroupwiseInvitationAnswer;

/* Whether the message @uid of @folder is a received appointment, task or
 * note; @out_appointment tells an appointment (only that can be accepted
 * tentatively) */
gboolean	e_groupwise_invitation_is	(CamelFolder *folder,
						 const gchar *uid,
						 gboolean *out_appointment);

/* Answers the invitations among @uids of @folder through GroupWise, as the
 * GroupWise client does: the POA tells the organizer, puts an accepted item
 * into the calendar and takes it out of the Mailbox */
void		e_groupwise_invitation_answer	(EShellView *shell_view,
						 ESourceRegistry *registry,
						 ESource *account,
						 CamelFolder *folder,
						 GPtrArray *uids,
						 EGroupwiseInvitationAnswer answer);

/* "Delegate and Delete" for a received meeting in the calendar: @item_id
 * of the GroupWise calendar @calendar; @client is refreshed afterwards */
void		e_groupwise_invitation_delegate_event
						(EShellView *shell_view,
						 ESourceRegistry *registry,
						 ESource *calendar,
						 const gchar *item_id,
						 ECalClient *client);

G_END_DECLS

#endif /* E_GROUPWISE_INVITATION_H */
