/*
 * e-gw-events-status.h: what the mail stores know about the events of the POA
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

#ifndef E_GW_EVENTS_STATUS_H
#define E_GW_EVENTS_STATUS_H

#include <glib.h>

G_BEGIN_DECLS

/*
 * The mail store of an account (Camel provider) and the settings window
 * (Evolution module) run in the same process: the store notes here how its
 * events stand, the window shows it. Keyed by the UID of the mail account.
 */
typedef struct {
	gchar *address;		/* "address:port" the POA tells to; NULL: it tells nowhere */
	guint listening;	/* the port Evolution listens on; 0: none */
	guint listen_failed;	/* the port Evolution could not listen on; 0: none */
	gint64 last_told;	/* g_get_real_time () of the last notification; 0: none */
	gint64 last_asked;	/* of the last question for the events; 0: none */
} EGwEventsStatus;

void		e_gw_events_status_set_address	(const gchar *uid,
						 const gchar *address);
void		e_gw_events_status_set_listening
						(const gchar *uid,
						 guint port,
						 guint failed_port);
void		e_gw_events_status_told		(const gchar *uid);
void		e_gw_events_status_asked	(const gchar *uid);
/* A copy, or NULL when the store of @uid noted nothing (yet) */
EGwEventsStatus *
		e_gw_events_status_dup		(const gchar *uid);
void		e_gw_events_status_free		(EGwEventsStatus *status);

G_END_DECLS

#endif /* E_GW_EVENTS_STATUS_H */
