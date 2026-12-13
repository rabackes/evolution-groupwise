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

G_BEGIN_DECLS

void		e_groupwise_filr_type_register	(GTypeModule *type_module);

/* The password in the keyring, kept for the server and the user name: after
 * a change of the address it does not go to the new server.
 * NULL: there is none */
gchar *		e_groupwise_filr_lookup_password_sync
						(const gchar *url,
						 const gchar *user,
						 GCancellable *cancellable);
/* @permanently: FALSE keeps it for the session */
gboolean	e_groupwise_filr_store_password_sync
						(const gchar *url,
						 const gchar *user,
						 const gchar *password,
						 gboolean permanently,
						 GCancellable *cancellable,
						 GError **error);

G_END_DECLS

#endif /* E_GROUPWISE_FILR_H */
