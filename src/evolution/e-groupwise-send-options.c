/*
 * e-groupwise-send-options.c: the GroupWise send options of a message
 * Copyright (C) 2026 bond Software Entwicklung GmbH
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
 * Options > GroupWise Send Options… in the composer, and a button in its
 * header bar, while a GroupWise account sends: what the GroupWise client
 * offers under Send Options for mail —
 * private, classification, categories, reply requested, expiration, delayed
 * delivery, concealed subject and a notification when a recipient deletes
 * the message. The categories are Evolution's labels, as everywhere else.
 * Priority and the read receipt stay with Evolution's own Options menu.
 *
 * The choice travels on the message as the header X-GroupWise-Send-Options,
 * which the GroupWise transport reads (camel-groupwise-mime.c) and turns
 * into the item's elements; the header itself is not sent. For any other
 * account the header is taken away again, so it never leaves through SMTP.
 */

#include <string.h>
#include <time.h>

#include <glib/gi18n-lib.h>

#include <e-util/e-util.h>
#include <composer/e-msg-composer.h>
#include <composer/e-composer-header-table.h>
#include <mail/e-mail-backend.h>
#include <mail/e-mail-label-list-store.h>
#include <mail/e-mail-ui-session.h>
#include <shell/e-shell.h>

#include "e-groupwise-send-options.h"
#include "e-groupwise-ui-utils.h"

/* As in camel-groupwise-mime.c */
#define SEND_OPTIONS_HEADER "X-GroupWise-Send-Options"

#define SEND_OPTIONS_ACTION "groupwise-send-options"

enum {
	REPLY_NONE,
	REPLY_CONVENIENT,
	REPLY_WITHIN
};

static const struct {
	const gchar *value;	/* ItemSecurity, NULL for Normal */
	const gchar *label;
} securities[] = {
	{ NULL, N_("Normal") },
	{ "Proprietary", N_("Proprietary") },
	{ "Confidential", N_("Confidential") },
	{ "Secret", N_("Secret") },
	{ "TopSecret", N_("Top Secret") },
	{ "ForYourEyesOnly", N_("For Your Eyes Only") }
};

typedef struct {
	gboolean private;
	guint security;		/* index into securities */
	gint reply;		/* REPLY_* */
	gint reply_days;
	gboolean expire;
	gint expire_days;
	gboolean delay;
	time_t delay_until;
	gboolean conceal;
	gboolean notify_deleted;
	gchar **labels;		/* tags of the labels, the categories */
} Options;

typedef struct {
	EExtension parent;

	Options options;
	gboolean groupwise;	/* a GroupWise account sends */
} EGroupwiseSendOptions;

typedef struct {
	EExtensionClass parent_class;
} EGroupwiseSendOptionsClass;

GType e_groupwise_send_options_get_type (void);

G_DEFINE_DYNAMIC_TYPE (EGroupwiseSendOptions, e_groupwise_send_options, E_TYPE_EXTENSION)

static EMsgComposer *
get_composer (EGroupwiseSendOptions *extension)
{
	return E_MSG_COMPOSER (e_extension_get_extensible (E_EXTENSION (extension)));
}

/* Whether @identity_uid is the identity of a GroupWise account */
static gboolean
identity_is_groupwise (ESourceRegistry *registry,
		       const gchar *identity_uid)
{
	ESource *identity, *collection;
	gboolean groupwise = FALSE;

	if (!identity_uid)
		return FALSE;

	identity = e_source_registry_ref_source (registry, identity_uid);
	if (!identity)
		return FALSE;

	collection = e_source_registry_find_extension (registry, identity, E_SOURCE_EXTENSION_COLLECTION);
	if (collection) {
		groupwise = g_strcmp0 (e_source_backend_get_backend_name (
			E_SOURCE_BACKEND (e_source_get_extension (collection, E_SOURCE_EXTENSION_COLLECTION))), "groupwise") == 0;
		g_object_unref (collection);
	}
	g_object_unref (identity);

	return groupwise;
}

/* The header for the options, NULL when nothing is chosen */
static gchar *
options_to_header (const Options *options)
{
	GString *str = g_string_new (NULL);

	if (options->private)
		g_string_append (str, "private=1; ");
	if (options->security > 0 && options->security < G_N_ELEMENTS (securities))
		g_string_append_printf (str, "security=%s; ", securities[options->security].value);
	if (options->reply == REPLY_CONVENIENT)
		g_string_append (str, "reply=convenient; ");
	else if (options->reply == REPLY_WITHIN && options->reply_days > 0)
		g_string_append_printf (str, "reply=%d; ", options->reply_days);
	if (options->expire && options->expire_days > 0)
		g_string_append_printf (str, "expire-days=%d; ", options->expire_days);
	if (options->delay && options->delay_until > 0) {
		GDateTime *dt = g_date_time_new_from_unix_utc (options->delay_until);

		if (dt) {
			gchar *iso = g_date_time_format (dt, "%Y-%m-%dT%H:%M:%SZ");

			g_string_append_printf (str, "delay=%s; ", iso);
			g_free (iso);
			g_date_time_unref (dt);
		}
	}
	if (options->conceal)
		g_string_append (str, "conceal=1; ");
	if (options->labels && *options->labels) {
		guint ii;

		g_string_append (str, "labels=");
		for (ii = 0; options->labels[ii]; ii++) {
			gchar *escaped = g_uri_escape_string (options->labels[ii], NULL, FALSE);

			g_string_append_printf (str, "%s%s", ii ? "," : "", escaped);
			g_free (escaped);
		}
		g_string_append (str, "; ");
	}
	if (options->notify_deleted)
		g_string_append (str, "notify-deleted=1; ");

	if (!str->len)
		return g_string_free (str, TRUE);

	g_string_truncate (str, str->len - 2);

	return g_string_free (str, FALSE);
}

/* Puts the options on the message of a GroupWise account, takes them away
 * for any other */
static void
sync_header (EGroupwiseSendOptions *extension)
{
	EMsgComposer *composer = get_composer (extension);
	gchar *value = extension->groupwise ? options_to_header (&extension->options) : NULL;

	if (value)
		e_msg_composer_set_header (composer, SEND_OPTIONS_HEADER, value);
	else
		e_msg_composer_remove_header (composer, SEND_OPTIONS_HEADER);
	g_free (value);
}

static void
identity_changed_cb (EComposerHeaderTable *table,
		     GParamSpec *param,
		     EGroupwiseSendOptions *extension)
{
	EMsgComposer *composer = get_composer (extension);
	ESourceRegistry *registry = e_shell_get_registry (e_msg_composer_get_shell (composer));
	EUIAction *action;
	EUIManager *ui_manager;
	gchar *identity_uid;

	identity_uid = e_composer_header_table_dup_identity_uid (table, NULL, NULL);
	extension->groupwise = identity_is_groupwise (registry, identity_uid);
	g_free (identity_uid);

	ui_manager = e_html_editor_get_ui_manager (e_msg_composer_get_editor (composer));
	action = e_ui_manager_get_action (ui_manager, SEND_OPTIONS_ACTION);
	if (action)
		e_ui_action_set_visible (action, extension->groupwise);
	/* Options > Request Delivery Status Notification asks the SMTP server;
	 * GroupWise does not use it and tracks every message itself (Delivery
	 * Status… of a sent message) */
	action = e_ui_manager_get_action (ui_manager, "delivery-status-notification");
	if (action)
		e_ui_action_set_visible (action, !extension->groupwise);

	sync_header (extension);
}

typedef struct {
	GtkWidget *private;
	GtkWidget *security;
	GPtrArray *label_buttons;	/* GtkCheckButton, tag as "tag" data */
	GtkWidget *reply_none;
	GtkWidget *reply_convenient;
	GtkWidget *reply_within;
	GtkWidget *reply_days;
	GtkWidget *expire;
	GtkWidget *expire_days;
	GtkWidget *delay;
	GtkWidget *delay_until;
	GtkWidget *conceal;
	GtkWidget *notify_deleted;
} Dialog;

static GtkWidget *
add_hint (GtkGrid *grid,
	  gint row,
	  const gchar *text)
{
	GtkWidget *label = gtk_label_new (text);

	gtk_label_set_xalign (GTK_LABEL (label), 0);
	gtk_label_set_line_wrap (GTK_LABEL (label), TRUE);
	gtk_label_set_max_width_chars (GTK_LABEL (label), 60);
	gtk_widget_set_margin_start (label, 24);
	gtk_style_context_add_class (gtk_widget_get_style_context (label), "dim-label");
	gtk_grid_attach (grid, label, 0, row, 2, 1);

	return label;
}

static GtkWidget *
add_days (GtkWidget *box)
{
	GtkWidget *spin = gtk_spin_button_new_with_range (1, 999, 1);

	gtk_box_pack_start (GTK_BOX (box), spin, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (box), gtk_label_new (_("days")), FALSE, FALSE, 0);

	return spin;
}

/* Evolution's labels for the four categories every GroupWise mailbox has
 * (as in camel-groupwise-labels.c) */
static const gchar *builtin_tags[] = {
	"$Labelimportant", "$Labelpersonal", "$Labeltodo", "$Labellater", NULL
};

/* Whether the message goes from a mailbox other than the account's own:
 * a proxy account, or another mailbox chosen in From. Its categories are
 * not Evolution's labels; the four every mailbox has are. */
static gboolean
sends_as_proxy (EMsgComposer *composer)
{
	ESourceRegistry *registry = e_shell_get_registry (e_msg_composer_get_shell (composer));
	EComposerHeaderTable *table = e_msg_composer_get_header_table (composer);
	ESource *identity;
	GList *accounts, *link;
	gchar *identity_uid, *address = NULL;
	gboolean proxy = FALSE;

	identity_uid = e_composer_header_table_dup_identity_uid (table, NULL, &address);
	identity = identity_uid ? e_source_registry_ref_source (registry, identity_uid) : NULL;
	if (!identity) {
		g_free (identity_uid);
		g_free (address);
		return FALSE;
	}

	/* An alias of the identity: in GroupWise a mailbox we may send as */
	if (address && *address && e_source_has_extension (identity, E_SOURCE_EXTENSION_MAIL_IDENTITY)) {
		const gchar *own = e_source_mail_identity_get_address (
			e_source_get_extension (identity, E_SOURCE_EXTENSION_MAIL_IDENTITY));

		proxy = own && g_ascii_strcasecmp (own, address) != 0;
	}

	accounts = e_source_registry_list_sources (registry, E_SOURCE_EXTENSION_MAIL_ACCOUNT);
	for (link = accounts; link && !proxy; link = g_list_next (link)) {
		ESource *account = link->data;

		if (g_strcmp0 (e_source_mail_account_get_identity_uid (
				e_source_get_extension (account, E_SOURCE_EXTENSION_MAIL_ACCOUNT)), identity_uid) == 0) {
			gchar *other = e_groupwise_ui_dup_proxy (account);

			proxy = other != NULL;
			g_free (other);
		}
	}
	g_list_free_full (accounts, g_object_unref);

	g_object_unref (identity);
	g_free (identity_uid);
	g_free (address);

	return proxy;
}

static EMailLabelListStore *
get_label_store (EMsgComposer *composer)
{
	EShellBackend *mail_backend = e_shell_get_backend_by_name (e_msg_composer_get_shell (composer), "mail");
	EMailSession *session;

	if (!E_IS_MAIL_BACKEND (mail_backend))
		return NULL;

	session = e_mail_backend_get_session (E_MAIL_BACKEND (mail_backend));

	return E_IS_MAIL_UI_SESSION (session) ? e_mail_ui_session_get_label_store (E_MAIL_UI_SESSION (session)) : NULL;
}

static void
dialog_update_sensitive (Dialog *dlg)
{
	gtk_widget_set_sensitive (dlg->reply_days, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg->reply_within)));
	gtk_widget_set_sensitive (dlg->expire_days, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg->expire)));
	gtk_widget_set_sensitive (dlg->delay_until, gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg->delay)));
}

static void
toggled_cb (GtkToggleButton *button,
	    Dialog *dlg)
{
	dialog_update_sensitive (dlg);
}

static void
action_send_options_cb (EUIAction *action,
			GVariant *parameter,
			gpointer user_data)
{
	EGroupwiseSendOptions *extension = user_data;
	EMsgComposer *composer = get_composer (extension);
	Options *options = &extension->options;
	GtkWidget *dialog, *content, *grid, *label, *box;
	EMailLabelListStore *label_store;
	GtkTreeIter iter;
	Dialog dlg;
	gint row = 0;
	guint ii;

	dialog = gtk_dialog_new_with_buttons (_("GroupWise Send Options"), GTK_WINDOW (composer),
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		_("_OK"), GTK_RESPONSE_OK,
		NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
	grid = gtk_grid_new ();
	gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
	gtk_grid_set_column_spacing (GTK_GRID (grid), 12);
	gtk_container_set_border_width (GTK_CONTAINER (grid), 12);
	gtk_box_pack_start (GTK_BOX (content), grid, TRUE, TRUE, 0);

	dlg.private = gtk_check_button_new_with_mnemonic (_("_Private"));
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (dlg.private), options->private);
	gtk_grid_attach (GTK_GRID (grid), dlg.private, 0, row++, 2, 1);
	add_hint (GTK_GRID (grid), row++, _("Users with proxy access to a recipient's mailbox do not see the message."));

	label = gtk_label_new_with_mnemonic (_("C_lassification:"));
	gtk_label_set_xalign (GTK_LABEL (label), 0);
	dlg.security = gtk_combo_box_text_new ();
	for (ii = 0; ii < G_N_ELEMENTS (securities); ii++)
		gtk_combo_box_text_append_text (GTK_COMBO_BOX_TEXT (dlg.security), _(securities[ii].label));
	gtk_combo_box_set_active (GTK_COMBO_BOX (dlg.security), options->security);
	gtk_label_set_mnemonic_widget (GTK_LABEL (label), dlg.security);
	gtk_widget_set_halign (dlg.security, GTK_ALIGN_START);
	gtk_widget_set_margin_top (label, 6);
	gtk_widget_set_margin_top (dlg.security, 6);
	gtk_grid_attach (GTK_GRID (grid), label, 0, row, 1, 1);
	gtk_grid_attach (GTK_GRID (grid), dlg.security, 1, row++, 1, 1);
	add_hint (GTK_GRID (grid), row++, _("Shown to the recipients above the message; it does not limit who may read it."));

	dlg.label_buttons = g_ptr_array_new ();
	label_store = get_label_store (composer);
	if (label_store && gtk_tree_model_get_iter_first (GTK_TREE_MODEL (label_store), &iter)) {
		GtkWidget *labels_grid = gtk_grid_new ();
		gboolean proxy = sends_as_proxy (composer);
		guint n_shown = 0;

		label = gtk_label_new (_("Categories:"));
		gtk_label_set_xalign (GTK_LABEL (label), 0);
		gtk_label_set_yalign (GTK_LABEL (label), 0);
		gtk_widget_set_margin_top (label, 6);
		gtk_grid_attach (GTK_GRID (grid), label, 0, row, 1, 1);

		/* Three to a row */
		gtk_grid_set_column_spacing (GTK_GRID (labels_grid), 18);
		gtk_grid_set_row_spacing (GTK_GRID (labels_grid), 2);
		gtk_widget_set_margin_top (labels_grid, 6);
		gtk_grid_attach (GTK_GRID (grid), labels_grid, 1, row++, 1, 1);

		do {
			gchar *tag = e_mail_label_list_store_get_tag (label_store, &iter);
			gchar *name, *shown, *markup;
			GtkWidget *check, *text;
#ifdef GW_LABEL_COLOR_RGBA
			GdkRGBA rgba;
#else
			GdkColor color;
#endif
			gboolean has_color;
			guint red = 0, green = 0, blue = 0;

			if (!tag || (proxy && !g_strv_contains (builtin_tags, tag))) {
				g_free (tag);
				continue;
			}

			name = e_mail_label_list_store_get_name (label_store, &iter);
			shown = e_str_without_underscores (name);
#ifdef GW_LABEL_COLOR_RGBA
			has_color = e_mail_label_list_store_get_color (label_store, &iter, &rgba);
			if (has_color) {
				red = (guint) (rgba.red * 255 + 0.5);
				green = (guint) (rgba.green * 255 + 0.5);
				blue = (guint) (rgba.blue * 255 + 0.5);
			}
#else
			has_color = e_mail_label_list_store_get_color (label_store, &iter, &color);
			if (has_color) {
				red = color.red >> 8;
				green = color.green >> 8;
				blue = color.blue >> 8;
			}
#endif
			if (has_color)
				markup = g_markup_printf_escaped ("<span foreground='#%02x%02x%02x'>\u25A0</span> %s",
					red, green, blue, shown);
			else
				markup = g_markup_escape_text (shown, -1);

			check = gtk_check_button_new ();
			text = gtk_label_new (NULL);
			gtk_label_set_markup (GTK_LABEL (text), markup);
			gtk_container_add (GTK_CONTAINER (check), text);
			gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (check),
				options->labels && g_strv_contains ((const gchar * const *) options->labels, tag));
			g_object_set_data_full (G_OBJECT (check), "tag", tag, g_free);
			gtk_grid_attach (GTK_GRID (labels_grid), check, n_shown % 3, n_shown / 3, 1, 1);
			g_ptr_array_add (dlg.label_buttons, check);
			n_shown++;

			g_free (markup);
			g_free (shown);
			g_free (name);
		} while (gtk_tree_model_iter_next (GTK_TREE_MODEL (label_store), &iter));

		add_hint (GTK_GRID (grid), row++, proxy ?
			_("Sending from another mailbox, only the four categories every GroupWise mailbox has can be given.") :
			_("The labels of Evolution are the categories of GroupWise. The message gets them in your Sent Items; GroupWise passes them on to recipients in the GroupWise system."));
	}

	label = gtk_label_new (_("Reply requested:"));
	gtk_label_set_xalign (GTK_LABEL (label), 0);
	gtk_label_set_yalign (GTK_LABEL (label), 0);
	gtk_widget_set_margin_top (label, 6);
	gtk_grid_attach (GTK_GRID (grid), label, 0, row, 1, 1);
	box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 2);
	gtk_widget_set_margin_top (box, 6);
	gtk_grid_attach (GTK_GRID (grid), box, 1, row++, 1, 1);
	dlg.reply_none = gtk_radio_button_new_with_mnemonic (NULL, _("_No"));
	dlg.reply_convenient = gtk_radio_button_new_with_mnemonic_from_widget (GTK_RADIO_BUTTON (dlg.reply_none),
		_("_When convenient"));
	gtk_box_pack_start (GTK_BOX (box), dlg.reply_none, FALSE, FALSE, 0);
	gtk_box_pack_start (GTK_BOX (box), dlg.reply_convenient, FALSE, FALSE, 0);
	{
		GtkWidget *hbox = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);

		dlg.reply_within = gtk_radio_button_new_with_mnemonic_from_widget (GTK_RADIO_BUTTON (dlg.reply_none),
			_("Wi_thin"));
		gtk_box_pack_start (GTK_BOX (hbox), dlg.reply_within, FALSE, FALSE, 0);
		dlg.reply_days = add_days (hbox);
		gtk_box_pack_start (GTK_BOX (box), hbox, FALSE, FALSE, 0);
	}
	gtk_spin_button_set_value (GTK_SPIN_BUTTON (dlg.reply_days), options->reply_days > 0 ? options->reply_days : 1);
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (
		options->reply == REPLY_CONVENIENT ? dlg.reply_convenient :
		options->reply == REPLY_WITHIN ? dlg.reply_within : dlg.reply_none), TRUE);

	box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_widget_set_margin_top (box, 6);
	dlg.expire = gtk_check_button_new_with_mnemonic (_("_Expires after"));
	gtk_box_pack_start (GTK_BOX (box), dlg.expire, FALSE, FALSE, 0);
	dlg.expire_days = add_days (box);
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (dlg.expire), options->expire);
	gtk_spin_button_set_value (GTK_SPIN_BUTTON (dlg.expire_days), options->expire_days > 0 ? options->expire_days : 7);
	gtk_grid_attach (GTK_GRID (grid), box, 0, row++, 2, 1);
	add_hint (GTK_GRID (grid), row++, _("GroupWise removes the message from the recipients' mailboxes then."));

	box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
	gtk_widget_set_margin_top (box, 6);
	dlg.delay = gtk_check_button_new_with_mnemonic (_("_Delay delivery until"));
	gtk_box_pack_start (GTK_BOX (box), dlg.delay, FALSE, FALSE, 0);
	dlg.delay_until = e_date_edit_new ();
	e_date_edit_set_show_time (E_DATE_EDIT (dlg.delay_until), TRUE);
	e_date_edit_set_allow_no_date_set (E_DATE_EDIT (dlg.delay_until), FALSE);
	e_date_edit_set_time (E_DATE_EDIT (dlg.delay_until),
		options->delay_until > time (NULL) ? options->delay_until : time (NULL) + 60 * 60);
	gtk_box_pack_start (GTK_BOX (box), dlg.delay_until, FALSE, FALSE, 0);
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (dlg.delay), options->delay);
	gtk_grid_attach (GTK_GRID (grid), box, 0, row++, 2, 1);
	add_hint (GTK_GRID (grid), row++, _("The message waits in Sent Items until then; the recipients get it at that time."));

	dlg.conceal = gtk_check_button_new_with_mnemonic (_("Co_nceal the subject"));
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (dlg.conceal), options->conceal);
	gtk_widget_set_margin_top (dlg.conceal, 6);
	gtk_grid_attach (GTK_GRID (grid), dlg.conceal, 0, row++, 2, 1);
	add_hint (GTK_GRID (grid), row++, _("The recipients see the subject only when they open the message."));

	dlg.notify_deleted = gtk_check_button_new_with_mnemonic (_("Notify me by mail when a recipient _deletes the message"));
	gtk_toggle_button_set_active (GTK_TOGGLE_BUTTON (dlg.notify_deleted), options->notify_deleted);
	gtk_widget_set_margin_top (dlg.notify_deleted, 6);
	gtk_grid_attach (GTK_GRID (grid), dlg.notify_deleted, 0, row++, 2, 1);
	add_hint (GTK_GRID (grid), row++, _("For a notification when it is opened, use Options > Request Read Receipt."));

	g_signal_connect (dlg.reply_within, "toggled", G_CALLBACK (toggled_cb), &dlg);
	g_signal_connect (dlg.expire, "toggled", G_CALLBACK (toggled_cb), &dlg);
	g_signal_connect (dlg.delay, "toggled", G_CALLBACK (toggled_cb), &dlg);
	dialog_update_sensitive (&dlg);

	gtk_widget_show_all (content);

	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		options->private = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.private));
		options->security = MAX (0, gtk_combo_box_get_active (GTK_COMBO_BOX (dlg.security)));
		options->reply = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.reply_convenient)) ? REPLY_CONVENIENT :
			gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.reply_within)) ? REPLY_WITHIN : REPLY_NONE;
		options->reply_days = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (dlg.reply_days));
		options->expire = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.expire));
		options->expire_days = gtk_spin_button_get_value_as_int (GTK_SPIN_BUTTON (dlg.expire_days));
		options->delay = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.delay));
		options->delay_until = e_date_edit_get_time (E_DATE_EDIT (dlg.delay_until));
		options->conceal = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.conceal));
		options->notify_deleted = gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (dlg.notify_deleted));
		{
			GPtrArray *tags = g_ptr_array_new ();

			for (ii = 0; ii < dlg.label_buttons->len; ii++) {
				GtkWidget *check = dlg.label_buttons->pdata[ii];

				if (gtk_toggle_button_get_active (GTK_TOGGLE_BUTTON (check)))
					g_ptr_array_add (tags, g_strdup (g_object_get_data (G_OBJECT (check), "tag")));
			}
			g_ptr_array_add (tags, NULL);
			g_strfreev (options->labels);
			options->labels = (gchar **) g_ptr_array_free (tags, FALSE);
		}

		sync_header (extension);
		e_content_editor_set_changed (e_html_editor_get_content_editor (e_msg_composer_get_editor (composer)), TRUE);
	}

	g_ptr_array_unref (dlg.label_buttons);
	gtk_widget_destroy (dialog);
}

/* A merged item goes after the composer's own, to the right of its menu
 * button in the header bar: put the menu button last again, so the button
 * sits left of it like the other ones */
static void
move_menu_button_last (EUIManager *ui_manager)
{
	EUIElement *root, *headerbar;
	guint ii, jj;

	root = e_ui_parser_get_root (e_ui_manager_get_parser (ui_manager));
	headerbar = root ? e_ui_element_get_child_by_id (root, "main-headerbar") : NULL;
	if (!headerbar)
		return;

	for (ii = 0; ii < e_ui_element_get_n_children (headerbar); ii++) {
		EUIElement *end = e_ui_element_get_child (headerbar, ii);

		if (!end || e_ui_element_get_kind (end) != E_UI_ELEMENT_KIND_END)
			continue;

		for (jj = 0; jj + 1 < e_ui_element_get_n_children (end); jj++) {
			EUIElement *child = e_ui_element_get_child (end, jj);

			if (child && e_ui_element_get_kind (child) == E_UI_ELEMENT_KIND_ITEM &&
			    g_strcmp0 (e_ui_element_item_get_action (child), "EMsgComposer::menu-button") == 0) {
				EUIElement *copy = e_ui_element_copy (child);

				/* removing frees it */
				e_ui_element_remove_child (end, child);
				e_ui_element_add_child (end, copy);
				break;
			}
		}
	}
}

static void
e_groupwise_send_options_constructed (GObject *object)
{
	static const gchar *eui =
		"<eui>"
		  "<headerbar id='main-headerbar'>"
		    "<end>"
		      "<item action='" SEND_OPTIONS_ACTION "' icon_only='true' css_classes='flat'/>"
		    "</end>"
		  "</headerbar>"
		  "<menu id='main-menu'>"
		    "<submenu action='options-menu'>"
		      "<separator/>"
		      "<item action='" SEND_OPTIONS_ACTION "' text_only='true'/>"
		    "</submenu>"
		  "</menu>"
		  "<toolbar id='main-toolbar-without-headerbar'>"
		    "<separator/>"
		    "<item action='" SEND_OPTIONS_ACTION "'/>"
		  "</toolbar>"
		"</eui>";

	static const EUIActionEntry entries[] = {
		{ SEND_OPTIONS_ACTION,
		  "document-properties-symbolic",
		  N_("GroupWise Send _Options…"),
		  NULL,
		  N_("Private, classification, reply requested, expiration, delayed delivery and more"),
		  action_send_options_cb, NULL, NULL, NULL }
	};

	EGroupwiseSendOptions *extension = (EGroupwiseSendOptions *) object;
	EMsgComposer *composer;
	EComposerHeaderTable *table;
	EUIManager *ui_manager;

	G_OBJECT_CLASS (e_groupwise_send_options_parent_class)->constructed (object);

	composer = get_composer (extension);
	ui_manager = e_html_editor_get_ui_manager (e_msg_composer_get_editor (composer));
	e_ui_manager_add_actions_with_eui_data (ui_manager, "groupwise-send-options", GETTEXT_PACKAGE,
		entries, G_N_ELEMENTS (entries), extension, eui);
	move_menu_button_last (ui_manager);

	table = e_msg_composer_get_header_table (composer);
	g_signal_connect_object (table, "notify::identity-uid", G_CALLBACK (identity_changed_cb), extension, 0);
	identity_changed_cb (table, NULL, extension);
}

static void
e_groupwise_send_options_finalize (GObject *object)
{
	EGroupwiseSendOptions *extension = (EGroupwiseSendOptions *) object;

	g_strfreev (extension->options.labels);

	G_OBJECT_CLASS (e_groupwise_send_options_parent_class)->finalize (object);
}

static void
e_groupwise_send_options_class_init (EGroupwiseSendOptionsClass *class)
{
	G_OBJECT_CLASS (class)->constructed = e_groupwise_send_options_constructed;
	G_OBJECT_CLASS (class)->finalize = e_groupwise_send_options_finalize;
	E_EXTENSION_CLASS (class)->extensible_type = E_TYPE_MSG_COMPOSER;
}

static void
e_groupwise_send_options_class_finalize (EGroupwiseSendOptionsClass *class)
{
}

static void
e_groupwise_send_options_init (EGroupwiseSendOptions *extension)
{
	extension->options.reply_days = 1;
	extension->options.expire_days = 7;
}

void
e_groupwise_send_options_type_register (GTypeModule *type_module)
{
	e_groupwise_send_options_register_type (type_module);
}
