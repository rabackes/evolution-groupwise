/*
 * e-groupwise-events-tab.c: the tab "Notification" of the settings window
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
 * How Evolution learns about changes in the mailbox (account options): it
 * asks the server for them every so often, and the server can tell at once,
 * connecting to a port of this computer. The tab shows how that stands —
 * the mail store of the account notes it (e-gw-events-status.h) — and
 * checks the notification: it adds a category to a message of the Mailbox
 * and takes it away again, which the server tells at once, and waits for
 * the notification. It also helps with the firewall.
 */

#include <glib/gi18n-lib.h>

#include "camel-groupwise-settings.h"
#include "e-gw-backend-utils.h"
#include "e-gw-category.h"
#include "e-gw-events-status.h"
#include "e-gw-folder.h"
#include "e-gw-xml.h"

#include "e-groupwise-events-port.h"
#include "e-groupwise-settings-window.h"
#include "e-groupwise-ui-utils.h"

#define REFRESH_SECONDS 1
#define CHECK_WAIT_SECONDS 15

typedef struct {
	GtkWidget *widget;
	GtkWidget *interval, *port, *address, *listening, *last_told, *last_asked;
	GtkWidget *check_button, *spinner, *result;
	GtkWidget *firewall;		/* box, filled for the port */
	ESourceRegistry *registry;
	ESource *source;
	guint refresh_id;
	guint firewall_port;		/* what the firewall box was made for */
	gint firewall_declined;		/* -1: not made yet */
	GCancellable *cancellable;	/* of a check */
	gint64 check_started;		/* real time of the first change; 0: no check */
	guint check_id;
} EventsTab;

/* ------------------------------------------------------------------ */

/* The account options live on the collection the mail account belongs to:
 * the source of @source or of a parent that has them (a new reference) */
static CamelGroupwiseSettings *
ref_settings (ESourceRegistry *registry,
	      ESource *source)
{
	CamelGroupwiseSettings *settings = NULL;
	const gchar *extension_name;
	guint depth;

	if (!registry || !source)
		return NULL;

	e_gw_backend_ensure_types ();
	extension_name = e_source_camel_get_extension_name ("groupwise");
	g_object_ref (source);
	for (depth = 0; source && depth < 4 && !settings; depth++) {
		const gchar *parent = e_source_get_parent (source);
		ESource *next;

		if (e_source_has_extension (source, extension_name)) {
			settings = CAMEL_GROUPWISE_SETTINGS (e_source_camel_get_settings (
				e_source_get_extension (source, extension_name)));
			g_object_ref (settings);
		}
		next = !settings && parent && *parent ? e_source_registry_ref_source (registry, parent) : NULL;
		g_object_unref (source);
		source = next;
	}
	g_clear_object (&source);

	return settings;
}

/* The port the server is to tell at; 0: it is not to */
static guint
wanted_port (CamelGroupwiseSettings *settings)
{
	if (!settings || !camel_groupwise_settings_get_use_events_interval (settings) ||
	    !camel_groupwise_settings_get_use_events_port (settings))
		return 0;

	return camel_groupwise_settings_get_events_port (settings);
}

static gchar *
format_time (gint64 real_time)
{
	GDateTime *time = g_date_time_new_from_unix_local (real_time / G_USEC_PER_SEC);
	GDateTime *now = g_date_time_new_now_local ();
	gchar *text;

	if (g_date_time_get_year (time) == g_date_time_get_year (now) &&
	    g_date_time_get_day_of_year (time) == g_date_time_get_day_of_year (now)) {
		gchar *clock = g_date_time_format (time, "%X");

		/* Translators: %s is a time of today, such as 12:34:56 */
		text = g_strdup_printf (_("today, %s"), clock);
		g_free (clock);
	} else {
		text = g_date_time_format (time, "%x %X");
	}
	g_date_time_unref (now);
	g_date_time_unref (time);

	return text;
}

static void
set_value (GtkWidget *label,
	   const gchar *text)
{
	if (g_strcmp0 (gtk_label_get_text (GTK_LABEL (label)), text) != 0)
		gtk_label_set_text (GTK_LABEL (label), text);
}

static void	refresh			(EventsTab *tab);

static void
ask_again_clicked_cb (GtkButton *button,
		      EventsTab *tab)
{
	e_groupwise_events_port_ask_again (tab->firewall_port);
	refresh (tab);
}

static void
open_clicked_cb (GtkButton *button,
		 EventsTab *tab)
{
	e_groupwise_events_port_open (GTK_WINDOW (gtk_widget_get_toplevel (tab->widget)), tab->firewall_port);
}

/* The firewall part, for @port (0: none) */
static void
fill_firewall (EventsTab *tab,
	       guint port)
{
	gboolean declined = port && e_groupwise_events_port_is_declined (port);
	GList *children, *link;
	GtkWidget *label, *button, *row;
	gchar *text;

	if (tab->firewall_port == port && tab->firewall_declined == (gint) declined)
		return;
	tab->firewall_port = port;
	tab->firewall_declined = declined;

	children = gtk_container_get_children (GTK_CONTAINER (tab->firewall));
	for (link = children; link; link = g_list_next (link))
		gtk_widget_destroy (link->data);
	g_list_free (children);
	if (!port)
		return;

	label = gtk_label_new (NULL);
	text = g_markup_printf_escaped ("<b>%s</b>", _("Firewall"));
	gtk_label_set_markup (GTK_LABEL (label), text);
	g_free (text);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (tab->firewall), label, FALSE, FALSE, 0);

	if (e_groupwise_events_port_in_flatpak ()) {
		text = g_strdup_printf (_("The firewall of this computer must let TCP port %u in. Evolution runs as a Flatpak "
			"here and cannot change the firewall itself: open the port as the administrator, in a terminal of "
			"this computer, with the script evolution-groupwise-open-port.sh or with firewalld directly:"), port);
		label = gtk_label_new (text);
		g_free (text);
		gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
		gtk_label_set_max_width_chars (GTK_LABEL (label), 70);
		gtk_label_set_xalign (GTK_LABEL (label), 0.0);
		gtk_box_pack_start (GTK_BOX (tab->firewall), label, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (tab->firewall), e_groupwise_events_port_commands_new (port), FALSE, FALSE, 0);
	} else if (e_groupwise_events_port_can_open ()) {
		text = g_strdup_printf (_("The firewall of this computer must let TCP port %u in."), port);
		label = gtk_label_new (text);
		g_free (text);
		gtk_label_set_xalign (GTK_LABEL (label), 0.0);
		gtk_box_pack_start (GTK_BOX (tab->firewall), label, FALSE, FALSE, 0);
		row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
		button = gtk_button_new_with_mnemonic (_("_Open the Port in the Firewall"));
		gtk_widget_set_tooltip_text (button, _("The system asks for the administrator's password"));
		g_signal_connect (button, "clicked", G_CALLBACK (open_clicked_cb), tab);
		gtk_box_pack_start (GTK_BOX (row), button, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (tab->firewall), row, FALSE, FALSE, 0);
	} else {
		text = g_strdup_printf (_("This computer has no firewalld (firewall-cmd). Let TCP port %u in "
			"with the firewall it uses."), port);
		label = gtk_label_new (text);
		g_free (text);
		gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
		gtk_label_set_xalign (GTK_LABEL (label), 0.0);
		gtk_box_pack_start (GTK_BOX (tab->firewall), label, FALSE, FALSE, 0);
	}

	if (declined) {
		row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
		text = g_strdup_printf (_("When the notifications do not arrive, Evolution does not ask about port %u any more."),
			port);
		label = gtk_label_new (text);
		g_free (text);
		gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
		gtk_label_set_xalign (GTK_LABEL (label), 0.0);
		gtk_box_pack_start (GTK_BOX (row), label, TRUE, TRUE, 0);
		button = gtk_button_new_with_mnemonic (_("As_k Again"));
		gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
		g_signal_connect (button, "clicked", G_CALLBACK (ask_again_clicked_cb), tab);
		gtk_box_pack_start (GTK_BOX (row), button, FALSE, FALSE, 0);
		gtk_box_pack_start (GTK_BOX (tab->firewall), row, FALSE, FALSE, 0);
	}
	gtk_widget_show_all (tab->firewall);
}

static void
refresh (EventsTab *tab)
{
	CamelGroupwiseSettings *settings = ref_settings (tab->registry, tab->source);
	EGwEventsStatus *status = tab->source ? e_gw_events_status_dup (e_source_get_uid (tab->source)) : NULL;
	gboolean polling = settings && camel_groupwise_settings_get_use_events_interval (settings);
	guint port = wanted_port (settings);
	gchar *text;

	if (polling)
		text = g_strdup_printf (g_dngettext (GETTEXT_PACKAGE, "every %u second", "every %u seconds",
			camel_groupwise_settings_get_events_interval (settings)),
			camel_groupwise_settings_get_events_interval (settings));
	else
		text = g_strdup (_("off"));
	set_value (tab->interval, text);
	g_free (text);

	if (port)
		text = g_strdup_printf (_("on, at port %u"), port);
	else
		text = g_strdup (_("off"));
	set_value (tab->port, text);
	g_free (text);

	set_value (tab->address, status && status->address ? status->address :
		port ? _("not set up yet") : "—");

	if (status && port && status->listening == port)
		text = g_strdup_printf (_("at port %u"), port);
	else if (status && port && status->listen_failed == port)
		text = g_strdup_printf (_("port %u cannot be used (another program uses it?)"), port);
	else
		text = g_strdup (port ? _("not yet") : "—");
	set_value (tab->listening, text);
	g_free (text);

	text = status && status->last_told ? format_time (status->last_told) : NULL;
	set_value (tab->last_told, text ? text : port ? _("none since Evolution started") : "—");
	g_free (text);

	text = status && status->last_asked ? format_time (status->last_asked) : NULL;
	set_value (tab->last_asked, text ? text : polling ? _("none yet") : "—");
	g_free (text);

	if (!tab->check_started && !tab->cancellable) {
		gtk_widget_set_sensitive (tab->check_button, status && port && status->listening == port);
		gtk_widget_set_tooltip_text (tab->check_button, port ? NULL :
			_("Switch on in the account options: let the server tell at once"));
	}

	fill_firewall (tab, port);
	e_gw_events_status_free (status);
	g_clear_object (&settings);
}

static gboolean
refresh_cb (gpointer user_data)
{
	refresh (user_data);

	return G_SOURCE_CONTINUE;
}

/* ------------------------------------------------------------------ */
/* The check */

typedef struct {
	ESourceRegistry *registry;
	ESource *source;
	gint64 started;
} CheckData;

static void
check_data_free (CheckData *data)
{
	g_object_unref (data->registry);
	g_object_unref (data->source);
	g_free (data);
}

static void
check_thread (GTask *task,
	      gpointer source_object,
	      gpointer task_data,
	      GCancellable *cancellable)
{
	CheckData *data = task_data;
	EGwConnection *cnc;
	GPtrArray *folders = NULL, *categories = NULL;
	EGwResponse *response = NULL;
	gchar *mailbox = NULL, *item_id = NULL, *category = NULL, *add = NULL, *remove = NULL;
	gchar **before = NULL;
	GError *error = NULL;
	guint ii;

	cnc = e_groupwise_ui_connect_items_sync (data->registry, data->source, cancellable, &error);
	if (cnc)
		folders = e_gw_connection_get_folder_list_sync (cnc, "folders", TRUE, cancellable, &error);
	for (ii = 0; folders && ii < folders->len && !mailbox; ii++) {
		EGwFolder *folder = folders->pdata[ii];

		if (folder->type == E_GW_FOLDER_TYPE_MAILBOX)
			mailbox = g_strdup (folder->id);
	}

	/* A message of the Mailbox, with its categories */
	if (mailbox)
		response = e_gw_connection_get_items_sync (cnc, mailbox, "id categories", NULL, 1, cancellable, &error);
	if (response) {
		xmlNode *item = e_gw_xml_first_child (e_gw_xml_find (e_gw_response_get_node (response), "items"), "item");
		gchar *raw = item ? e_gw_xml_dup_text (item, "id") : NULL;

		item_id = raw ? e_gw_clean_id (raw) : NULL;
		before = item ? e_gw_item_dup_categories (item) : NULL;
		g_free (raw);
	}

	/* A category it does not have */
	if (item_id)
		categories = e_gw_connection_get_categories_sync (cnc, cancellable, &error);
	for (ii = 0; categories && ii < categories->len && !category; ii++) {
		EGwCategory *cat = categories->pdata[ii];

		if (cat->id && (!before || !g_strv_contains ((const gchar * const *) before, cat->id)))
			category = g_strdup (cat->id);
	}

	if (category) {
		GPtrArray *after = g_ptr_array_new ();

		for (ii = 0; before && before[ii]; ii++)
			g_ptr_array_add (after, before[ii]);
		g_ptr_array_add (after, category);
		g_ptr_array_add (after, NULL);
		add = e_gw_categories_updates_xml ((const gchar * const *) before, (const gchar * const *) after->pdata);
		remove = e_gw_categories_updates_xml ((const gchar * const *) after->pdata, (const gchar * const *) before);
		g_ptr_array_unref (after);

		data->started = g_get_real_time ();
		g_debug ("events check: category on %s and off again", item_id);
		if (e_gw_connection_modify_item_sync (cnc, item_id, add, cancellable, &error))
			e_gw_connection_modify_item_sync (cnc, item_id, remove, cancellable, &error);
	} else if (!error) {
		g_set_error_literal (&error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND, item_id ?
			_("There is no category to change the message with.") :
			_("There is no message in the Mailbox to make a change with."));
	}

	if (cnc) {
		e_gw_connection_logout_sync (cnc, NULL);
		g_object_unref (cnc);
	}
	if (folders)
		g_ptr_array_unref (folders);
	if (categories)
		g_ptr_array_unref (categories);
	if (response)
		e_gw_response_free (response);
	g_strfreev (before);
	g_free (mailbox);
	g_free (item_id);
	g_free (category);
	g_free (add);
	g_free (remove);

	if (error)
		g_task_return_error (task, error);
	else
		g_task_return_boolean (task, TRUE);
}

static void
check_finish (EventsTab *tab,
	      const gchar *result)
{
	if (tab->check_id) {
		g_source_remove (tab->check_id);
		tab->check_id = 0;
	}
	tab->check_started = 0;
	gtk_spinner_stop (GTK_SPINNER (tab->spinner));
	gtk_widget_hide (tab->spinner);
	gtk_label_set_text (GTK_LABEL (tab->result), result);
	refresh (tab);
}

static gboolean
check_wait_cb (gpointer user_data)
{
	EventsTab *tab = user_data;
	EGwEventsStatus *status = e_gw_events_status_dup (e_source_get_uid (tab->source));
	gint64 now = g_get_real_time ();
	gchar *text;

	if (status && status->last_told >= tab->check_started) {
		text = g_strdup_printf (_("The server's notification arrived after %.1f seconds: it reaches this computer."),
			(status->last_told - tab->check_started) / (gdouble) G_USEC_PER_SEC);
		check_finish (tab, text);
		g_free (text);
		tab->check_id = 0;
		e_gw_events_status_free (status);
		return G_SOURCE_REMOVE;
	}
	e_gw_events_status_free (status);

	if (now - tab->check_started > CHECK_WAIT_SECONDS * G_USEC_PER_SEC) {
		text = g_strdup_printf (_("No notification arrived within %u seconds. Most likely the firewall of this computer "
			"does not let the server in (see below), or the server cannot reach this computer at all, as from "
			"outside the company network. The changes still show, after the interval set for the account."),
			CHECK_WAIT_SECONDS);
		tab->check_id = 0;
		check_finish (tab, text);
		g_free (text);
		return G_SOURCE_REMOVE;
	}

	return G_SOURCE_CONTINUE;
}

static void
check_done (GObject *source_object,
	    GAsyncResult *result,
	    gpointer user_data)
{
	EventsTab *tab = user_data;
	CheckData *data = g_task_get_task_data (G_TASK (result));
	GError *error = NULL;

	if (!g_task_propagate_boolean (G_TASK (result), &error)) {
		if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
			gchar *text = g_strdup_printf (_("The check failed: %s"), error->message);

			g_clear_object (&tab->cancellable);
			tab->check_started = 1;	/* for check_finish */
			check_finish (tab, text);
			g_free (text);
		}
		g_clear_error (&error);
		return;
	}

	g_clear_object (&tab->cancellable);
	tab->check_started = data->started;
	gtk_label_set_text (GTK_LABEL (tab->result), _("Waiting for the server's notification…"));
	tab->check_id = g_timeout_add (250, check_wait_cb, tab);
}

static void
check_clicked_cb (GtkButton *button,
		  EventsTab *tab)
{
	CheckData *data;
	GTask *task;

	if (!tab->source || tab->cancellable || tab->check_started)
		return;

	gtk_widget_set_sensitive (tab->check_button, FALSE);
	gtk_widget_show (tab->spinner);
	gtk_spinner_start (GTK_SPINNER (tab->spinner));
	gtk_label_set_text (GTK_LABEL (tab->result), _("Changing a message of the Mailbox…"));

	data = g_new0 (CheckData, 1);
	data->registry = g_object_ref (tab->registry);
	data->source = g_object_ref (tab->source);
	tab->cancellable = g_cancellable_new ();
	task = g_task_new (NULL, tab->cancellable, check_done, tab);
	g_task_set_task_data (task, data, (GDestroyNotify) check_data_free);
	g_task_run_in_thread (task, check_thread);
	g_object_unref (task);
}

/* ------------------------------------------------------------------ */

static GtkWidget *
add_row (GtkGrid *grid,
	 gint row,
	 const gchar *caption)
{
	GtkWidget *label = gtk_label_new (caption), *value = gtk_label_new (NULL);

	gtk_label_set_xalign (GTK_LABEL (label), 1.0);
	gtk_style_context_add_class (gtk_widget_get_style_context (label), "dim-label");
	gtk_grid_attach (grid, label, 0, row, 1, 1);
	gtk_label_set_xalign (GTK_LABEL (value), 0.0);
	gtk_label_set_selectable (GTK_LABEL (value), TRUE);
	gtk_widget_set_can_focus (value, FALSE);
	gtk_widget_set_hexpand (value, TRUE);
	gtk_grid_attach (grid, value, 1, row, 1, 1);

	return value;
}

static gpointer
events_new_tab (void)
{
	EventsTab *tab = g_new0 (EventsTab, 1);
	GtkWidget *box, *grid, *label, *row;
	GtkGrid *g;
	gchar *text;

	tab->firewall_declined = -1;
	box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
	gtk_container_set_border_width (GTK_CONTAINER (box), 12);
	tab->widget = box;

	label = gtk_label_new (_("Evolution learns about changes in the mailbox in two ways: it asks the server for them "
		"every so often, and the server can tell at once when something changes, connecting to a port of this "
		"computer. Both are account options (Edit → Preferences → Mail Accounts → Edit)."));
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 70);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);

	grid = gtk_grid_new ();
	g = GTK_GRID (grid);
	gtk_grid_set_row_spacing (g, 6);
	gtk_grid_set_column_spacing (g, 12);
	tab->interval = add_row (g, 0, _("Asking for changes:"));
	tab->port = add_row (g, 1, _("The server tells at once:"));
	tab->address = add_row (g, 2, _("The server tells to:"));
	tab->listening = add_row (g, 3, _("Evolution listens:"));
	tab->last_told = add_row (g, 4, _("Last notification:"));
	tab->last_asked = add_row (g, 5, _("Last question for changes:"));
	gtk_box_pack_start (GTK_BOX (box), grid, FALSE, FALSE, 0);

	label = gtk_label_new (NULL);
	text = g_markup_printf_escaped ("<b>%s</b>", _("Check"));
	gtk_label_set_markup (GTK_LABEL (label), text);
	g_free (text);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);

	label = gtk_label_new (_("The check adds a category to a message of the Mailbox and takes it away again at once. "
		"The server tells such a change at once: when its notification arrives, it reaches this computer."));
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 70);
	gtk_label_set_xalign (GTK_LABEL (label), 0.0);
	gtk_box_pack_start (GTK_BOX (box), label, FALSE, FALSE, 0);

	row = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 12);
	tab->check_button = gtk_button_new_with_mnemonic (_("C_heck the Notification"));
	g_signal_connect (tab->check_button, "clicked", G_CALLBACK (check_clicked_cb), tab);
	gtk_widget_set_valign (tab->check_button, GTK_ALIGN_START);
	gtk_box_pack_start (GTK_BOX (row), tab->check_button, FALSE, FALSE, 0);
	tab->spinner = gtk_spinner_new ();
	gtk_widget_set_no_show_all (tab->spinner, TRUE);
	gtk_widget_set_valign (tab->spinner, GTK_ALIGN_START);
	gtk_box_pack_start (GTK_BOX (row), tab->spinner, FALSE, FALSE, 0);
	tab->result = gtk_label_new (NULL);
	gtk_label_set_line_wrap (GTK_LABEL (tab->result), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (tab->result), 55);
	gtk_label_set_xalign (GTK_LABEL (tab->result), 0.0);
	gtk_label_set_selectable (GTK_LABEL (tab->result), TRUE);
	gtk_widget_set_can_focus (tab->result, FALSE);
	gtk_box_pack_start (GTK_BOX (row), tab->result, TRUE, TRUE, 0);
	gtk_box_pack_start (GTK_BOX (box), row, FALSE, FALSE, 0);

	tab->firewall = gtk_box_new (GTK_ORIENTATION_VERTICAL, 6);
	gtk_box_pack_start (GTK_BOX (box), tab->firewall, FALSE, FALSE, 0);

	return tab;
}

static void
events_set_account (gpointer tab_ptr,
		    ESourceRegistry *registry,
		    ESource *account_source)
{
	EventsTab *tab = tab_ptr;

	tab->registry = g_object_ref (registry);
	tab->source = g_object_ref (account_source);
	refresh (tab);
	tab->refresh_id = g_timeout_add_seconds (REFRESH_SECONDS, refresh_cb, tab);
}

static GtkWidget *
events_get_widget (gpointer tab)
{
	return ((EventsTab *) tab)->widget;
}

/* Nothing of it is a setting the server keeps */
static gpointer
events_load_sync (EGwConnection *cnc,
		  GCancellable *cancellable,
		  GError **error)
{
	return NULL;
}

static void
events_fill (gpointer tab,
	     gpointer data)
{
}

static gpointer
events_collect (gpointer tab)
{
	return NULL;
}

static gboolean
events_apply_sync (gpointer changes,
		   EGwConnection *cnc,
		   GCancellable *cancellable,
		   GError **error)
{
	return TRUE;
}

static void
events_free_nothing (gpointer data)
{
}

static void
events_free_tab (gpointer tab_ptr)
{
	EventsTab *tab = tab_ptr;

	if (tab->refresh_id)
		g_source_remove (tab->refresh_id);
	if (tab->check_id)
		g_source_remove (tab->check_id);
	/* A check still running finds the tab gone: its callback must not run */
	if (tab->cancellable) {
		g_cancellable_cancel (tab->cancellable);
		g_object_unref (tab->cancellable);
	}
	g_clear_object (&tab->registry);
	g_clear_object (&tab->source);
	g_free (tab);
}

const EGroupwiseSettingsTab *
e_groupwise_events_tab (void)
{
	static const EGroupwiseSettingsTab tab = {
		N_("Notification"),
		events_new_tab,
		events_get_widget,
		events_load_sync,
		events_fill,
		events_collect,
		events_apply_sync,
		events_free_nothing,
		events_free_nothing,
		events_free_tab,
		events_set_account
	};

	return &tab;
}
