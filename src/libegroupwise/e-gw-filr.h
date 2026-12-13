/*
 * e-gw-filr.h: files in OpenText Filr, for attachments sent as links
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

#ifndef E_GW_FILR_H
#define E_GW_FILR_H

#include <gio/gio.h>

G_BEGIN_DECLS

/*
 * The REST interface of a Filr server, as far as a mail client needs it to
 * send attachments as links: the file goes into the hidden folder Filr
 * keeps for the mail plug-ins of a user and gets a public link with an
 * expiration date.
 *
 * Errors are in the G_IO_ERROR domain; PERMISSION_DENIED means that user
 * name or password are wrong.
 */
typedef struct _EGwFilr EGwFilr;

/* What the server says about the user and about attachments in mails */
typedef struct {
	gchar *version;		/* of the server, may be NULL */
	gchar *user_name;	/* full name of the user, may be NULL */
	gchar *folder_id;	/* the hidden folder for mail attachments */
	gboolean enabled;	/* the administrator allows the mail plug-ins */
	gboolean anonymous;	/* ... and links that need no login */
	guint limit_mb;		/* send attachments as links from this size; 0: not given */
	guint days_to_expire;	/* of the links */
} EGwFilrInfo;

typedef struct {
	gchar *file_id;
	gchar *entry_id;	/* what is shared */
	gchar *name;		/* on the server: differs if the name was taken */
	gchar *url;		/* download without login */
	gint64 expires;		/* Unix time, 0: unknown */
} EGwFilrFile;

typedef void	(*EGwFilrProgressFunc)		(guint64 sent,
						 guint64 total,
						 gpointer user_data);

/* The address as the user may type it ("filr.example.com", with or without
 * https:// and a path) as "https://host[:port]". NULL for an address that
 * cannot be used; http:// is one, except for this computer. */
gchar *		e_gw_filr_normalize_url		(const gchar *url,
						 GError **error);

EGwFilr *	e_gw_filr_new			(const gchar *url,
						 const gchar *user,
						 const gchar *password,
						 GError **error);
void		e_gw_filr_free			(EGwFilr *filr);

EGwFilrInfo *	e_gw_filr_get_info_sync		(EGwFilr *filr,
						 GCancellable *cancellable,
						 GError **error);
void		e_gw_filr_info_free		(EGwFilrInfo *info);

/* Uploads @file as @name into the folder @folder_id. A name that is taken
 * gets a suffix. The server checks the content with a checksum. */
EGwFilrFile *	e_gw_filr_upload_sync		(EGwFilr *filr,
						 const gchar *folder_id,
						 const gchar *name,
						 GFile *file,
						 EGwFilrProgressFunc progress,
						 gpointer user_data,
						 GCancellable *cancellable,
						 GError **error);

/* Makes the public link: sets url and expires of @file */
gboolean	e_gw_filr_share_sync		(EGwFilr *filr,
						 EGwFilrFile *file,
						 guint days_to_expire,
						 GCancellable *cancellable,
						 GError **error);

/* Deletes the file; its link goes with it */
gboolean	e_gw_filr_delete_sync		(EGwFilr *filr,
						 const gchar *file_id,
						 GCancellable *cancellable,
						 GError **error);
void		e_gw_filr_file_free		(EGwFilrFile *file);

G_END_DECLS

#endif /* E_GW_FILR_H */
