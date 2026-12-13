/*
 * e-groupwise-ui-utils.c: helpers of the Evolution module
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

#include <glib/gi18n-lib.h>

#include "e-gw-backend-utils.h"

#include "e-gw-folder.h"
#include "e-groupwise-ui-utils.h"

ESource *
e_groupwise_ui_ref_account_source (ESourceRegistry *registry,
				   CamelService *service)
{
	CamelProvider *provider = service ? camel_service_get_provider (service) : NULL;

	if (!provider || g_strcmp0 (provider->protocol, "groupwise") != 0)
		return NULL;

	return e_source_registry_ref_source (registry, camel_service_get_uid (service));
}

gchar *
e_groupwise_ui_dup_proxy (ESource *source)
{
	const gchar *extension_name;

	g_return_val_if_fail (E_IS_SOURCE (source), NULL);

	e_gw_backend_ensure_types ();
	extension_name = e_source_camel_get_extension_name ("groupwise");
	if (!e_source_has_extension (source, extension_name))
		return NULL;

	return camel_groupwise_settings_dup_proxy (CAMEL_GROUPWISE_SETTINGS (
		e_source_camel_get_settings (e_source_get_extension (source, extension_name))));
}

gboolean
e_groupwise_ui_is_proxy_store (CamelService *service)
{
	CamelProvider *provider = service ? camel_service_get_provider (service) : NULL;
	CamelSettings *settings;
	gchar *proxy = NULL;
	gboolean is_proxy;

	if (!provider || g_strcmp0 (provider->protocol, "groupwise") != 0)
		return FALSE;

	settings = camel_service_ref_settings (service);
	if (CAMEL_IS_GROUPWISE_SETTINGS (settings))
		proxy = camel_groupwise_settings_dup_proxy (CAMEL_GROUPWISE_SETTINGS (settings));
	g_clear_object (&settings);
	is_proxy = proxy != NULL;
	g_free (proxy);

	return is_proxy;
}

gchar *
e_groupwise_ui_lookup_password_sync (ESourceRegistry *registry,
				     ESource *account_source,
				     GCancellable *cancellable)
{
	ESource *collection, *source;
	gchar *password = NULL;

	/* The password is kept with the collection of the account (or with a
	 * single mail account, like a proxy account) */
	collection = e_source_registry_find_extension (registry, account_source, E_SOURCE_EXTENSION_COLLECTION);
	source = collection ? collection : account_source;
	if (!e_source_lookup_password_sync (source, cancellable, &password, NULL) || !password) {
		g_clear_pointer (&password, e_util_safe_free_string);
		if (source != account_source)
			e_source_lookup_password_sync (account_source, cancellable, &password, NULL);
	}
	/* Asked for a calendar or address book: the password may be kept
	 * with the mail account of the collection */
	if ((!password || !*password) && collection) {
		GList *sources = e_source_registry_list_sources (registry, E_SOURCE_EXTENSION_MAIL_ACCOUNT), *link;

		for (link = sources; link && (!password || !*password); link = g_list_next (link)) {
			ESource *mail = link->data;

			if (mail != account_source && g_strcmp0 (e_source_get_parent (mail), e_source_get_uid (collection)) == 0) {
				g_clear_pointer (&password, e_util_safe_free_string);
				e_source_lookup_password_sync (mail, cancellable, &password, NULL);
			}
		}
		g_list_free_full (sources, g_object_unref);
	}
	g_clear_object (&collection);
	if (password && !*password)
		g_clear_pointer (&password, e_util_safe_free_string);

	return password;
}

static EGwConnection *
connect_account_sync (ESourceRegistry *registry,
		      ESource *account_source,
		      gboolean for_settings,
		      GCancellable *cancellable,
		      GError **error)
{
	CamelGroupwiseSettings *settings;
	ENamedParameters *credentials;
	ESourceAuthenticationResult result = E_SOURCE_AUTHENTICATION_ERROR;
	ESource *collection;
	EGwConnection *cnc;
	gchar *password, *proxy;

	collection = e_source_registry_find_extension (registry, account_source, E_SOURCE_EXTENSION_COLLECTION);
	password = e_groupwise_ui_lookup_password_sync (registry, account_source, cancellable);
	if (!password) {
		g_clear_object (&collection);
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
			_("The password of the account is not in the keyring; let Evolution remember it"));
		return NULL;
	}

	settings = e_gw_backend_ref_settings (registry, account_source);
	if (!settings) {
		e_util_safe_free_string (password);
		g_clear_object (&collection);
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, _("The account has no GroupWise settings"));
		return NULL;
	}

	credentials = e_named_parameters_new ();
	e_named_parameters_set (credentials, E_SOURCE_CREDENTIAL_PASSWORD, password);
	e_util_safe_free_string (password);

	/* A proxy account: the settings of the other mailbox, in a proxy login.
	 * The trust in the server certificate is kept in the collection. */
	proxy = camel_groupwise_settings_dup_proxy (settings);
	cnc = e_gw_backend_connect_sync (registry, collection ? collection : account_source, settings, proxy, credentials, &result,
		NULL, NULL, cancellable, error);
	e_named_parameters_free (credentials);
	g_object_unref (settings);
	g_clear_object (&collection);

	if (!cnc && error && !*error)
		g_set_error_literal (error, G_IO_ERROR, G_IO_ERROR_FAILED,
			result == E_SOURCE_AUTHENTICATION_REJECTED ? _("The password was not accepted") :
			_("Cannot connect to the GroupWise server"));

	/* Its settings only with the right to change them */
	if (for_settings && cnc && proxy && !(e_gw_connection_get_proxy_rights (cnc) & E_GW_PROXY_SETUP)) {
		g_set_error (error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
			_("%s has not granted you the right to change settings, rules and folders"), proxy);
		e_gw_connection_logout_sync (cnc, NULL);
		g_clear_object (&cnc);
	}
	g_free (proxy);

	return cnc;
}

EGwConnection *
e_groupwise_ui_connect_sync (ESourceRegistry *registry,
			     ESource *account_source,
			     GCancellable *cancellable,
			     GError **error)
{
	return connect_account_sync (registry, account_source, TRUE, cancellable, error);
}

EGwConnection *
e_groupwise_ui_connect_items_sync (ESourceRegistry *registry,
				   ESource *account_source,
				   GCancellable *cancellable,
				   GError **error)
{
	return connect_account_sync (registry, account_source, FALSE, cancellable, error);
}

/* The Camel full names of the folders, as the store builds them */
GHashTable *
e_groupwise_ui_folder_ids (GPtrArray *folders)
{
	GHashTable *by_id = g_hash_table_new (g_str_hash, g_str_equal);
	GHashTable *ids = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, g_free);
	guint ii;

	for (ii = 0; ii < folders->len; ii++) {
		EGwFolder *folder = folders->pdata[ii];

		g_hash_table_insert (by_id, folder->id, folder);
	}
	for (ii = 0; ii < folders->len; ii++) {
		EGwFolder *folder = folders->pdata[ii], *up = folder;
		GString *path = g_string_new (NULL);
		guint depth = 0;

		while (up && up->type != E_GW_FOLDER_TYPE_ROOT && depth++ < 64) {
			gchar *name = g_strdup (up->name && *up->name ? up->name : up->id);

			g_strdelimit (name, "/", '_');
			if (path->len)
				g_string_prepend_c (path, '/');
			g_string_prepend (path, name);
			g_free (name);
			up = up->parent_id ? g_hash_table_lookup (by_id, up->parent_id) : NULL;
		}
		if (path->len)
			g_hash_table_insert (ids, g_string_free (path, FALSE), g_strdup (folder->id));
		else
			g_string_free (path, TRUE);
	}
	g_hash_table_destroy (by_id);

	return ids;
}

/* The name of a folder as the folder list shows it: the system folders in
 * the user's language (the POA names them in English) */
gchar *
e_groupwise_ui_dup_folder_name (const EGwFolder *folder)
{
	static const struct {
		EGwFolderType type;
		const gchar *name;
	} system_folders[] = {
		{ E_GW_FOLDER_TYPE_MAILBOX, N_("Mailbox") },
		{ E_GW_FOLDER_TYPE_JUNK, N_("Junk Mail") },
		{ E_GW_FOLDER_TYPE_TRASH, N_("Trash") },
		{ E_GW_FOLDER_TYPE_SENT_ITEMS, N_("Sent Items") },
		{ E_GW_FOLDER_TYPE_DRAFT, N_("Work In Progress") },
		{ E_GW_FOLDER_TYPE_CABINET, N_("Cabinet") },
		{ E_GW_FOLDER_TYPE_CHECKLIST, N_("Tasklist") },
		{ E_GW_FOLDER_TYPE_CALENDAR, N_("Calendar") },
		{ E_GW_FOLDER_TYPE_CONTACTS, N_("Contacts") },
		{ E_GW_FOLDER_TYPE_DOCUMENTS, N_("Documents") }
	};
	const gchar *name = folder->name && *folder->name ? folder->name : folder->id;
	guint ii;

	if (folder->type == E_GW_FOLDER_TYPE_ROOT) {
		/* "User One Home" */
		if (g_str_has_suffix (name, " Home")) {
			gchar *user = g_strndup (name, strlen (name) - strlen (" Home"));
			/* Translators: the top of the folder list of a mailbox; %s is the name of its user */
			gchar *text = g_strdup_printf (_("%s Home"), user);

			g_free (user);
			return text;
		}
		return g_strdup (name);
	}

	for (ii = 0; folder->kind == E_GW_FOLDER_KIND_SYSTEM && ii < G_N_ELEMENTS (system_folders); ii++) {
		if (folder->type == system_folders[ii].type)
			return g_strdup (_(system_folders[ii].name));
	}

	return g_strdup (name);
}
