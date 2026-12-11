/*
 * e-gw-events-status.c: what the mail stores know about the events of the POA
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

#include "e-gw-events-status.h"

static GMutex lock;
static GHashTable *statuses;	/* UID -> EGwEventsStatus */

void
e_gw_events_status_free (EGwEventsStatus *status)
{
	if (status) {
		g_free (status->address);
		g_free (status);
	}
}

/* Called with the lock held */
static EGwEventsStatus *
lookup (const gchar *uid)
{
	EGwEventsStatus *status;

	if (!statuses)
		statuses = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, (GDestroyNotify) e_gw_events_status_free);
	status = g_hash_table_lookup (statuses, uid);
	if (!status) {
		status = g_new0 (EGwEventsStatus, 1);
		g_hash_table_insert (statuses, g_strdup (uid), status);
	}

	return status;
}

void
e_gw_events_status_set_address (const gchar *uid,
				const gchar *address)
{
	EGwEventsStatus *status;

	g_return_if_fail (uid != NULL);

	g_mutex_lock (&lock);
	status = lookup (uid);
	g_free (status->address);
	status->address = address && *address ? g_strdup (address) : NULL;
	g_mutex_unlock (&lock);
}

void
e_gw_events_status_set_listening (const gchar *uid,
				  guint port,
				  guint failed_port)
{
	EGwEventsStatus *status;

	g_return_if_fail (uid != NULL);

	g_mutex_lock (&lock);
	status = lookup (uid);
	status->listening = port;
	status->listen_failed = failed_port;
	g_mutex_unlock (&lock);
}

void
e_gw_events_status_told (const gchar *uid)
{
	g_return_if_fail (uid != NULL);

	g_mutex_lock (&lock);
	lookup (uid)->last_told = g_get_real_time ();
	g_mutex_unlock (&lock);
}

void
e_gw_events_status_asked (const gchar *uid)
{
	g_return_if_fail (uid != NULL);

	g_mutex_lock (&lock);
	lookup (uid)->last_asked = g_get_real_time ();
	g_mutex_unlock (&lock);
}

EGwEventsStatus *
e_gw_events_status_dup (const gchar *uid)
{
	EGwEventsStatus *status, *copy = NULL;

	g_return_val_if_fail (uid != NULL, NULL);

	g_mutex_lock (&lock);
	status = statuses ? g_hash_table_lookup (statuses, uid) : NULL;
	if (status) {
		copy = g_memdup2 (status, sizeof (EGwEventsStatus));
		copy->address = g_strdup (status->address);
	}
	g_mutex_unlock (&lock);

	return copy;
}
