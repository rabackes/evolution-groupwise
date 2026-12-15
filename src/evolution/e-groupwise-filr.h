/*
 * e-groupwise-filr.h: large attachments as links to files in OpenText Filr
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

#ifndef E_GROUPWISE_FILR_H
#define E_GROUPWISE_FILR_H

#include <gio/gio.h>
#include <libedataserver/libedataserver.h>

#include "e-gw-filr.h"

G_BEGIN_DECLS

void		e_groupwise_filr_type_register	(GTypeModule *type_module);

/* The password in the keyring, kept for the server and the user name: after
 * a change of the address it does not go to the new server. Without one,
 * and when @user is the user of the GroupWise account @account_source (may
 * be NULL), the password of that account: Filr and GroupWise usually log in
 * against the same directory. NULL: there is none */
gchar *		e_groupwise_filr_lookup_password_sync
						(const gchar *url,
						 const gchar *user,
						 ESourceRegistry *registry,
						 ESource *account_source,
						 GCancellable *cancellable);
/* @permanently: FALSE keeps it for the session */
gboolean	e_groupwise_filr_store_password_sync
						(const gchar *url,
						 const gchar *user,
						 const gchar *password,
						 gboolean permanently,
						 GCancellable *cancellable,
						 GError **error);

/* What of the Filr server's settings keeps links for mail attachments
 * from working, for the user; NULL: nothing */
const gchar *	e_groupwise_filr_policy_problem	(const EGwFilrInfo *info);

/* Filr keeps a file after its link has expired: shortly after the start
 * and then once a day, while online, the files of all GroupWise accounts
 * with Filr whose links have all expired are deleted there, quietly */
void		e_groupwise_filr_cleanup_start	(ESourceRegistry *registry);

G_END_DECLS

#endif /* E_GROUPWISE_FILR_H */
