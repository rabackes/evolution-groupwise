/*
 * e-groupwise-credentials-prompter-impl-aa.c: GroupWise Advanced Authentication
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
 * The credentials prompter implementation for GroupWise post offices that use
 * Advanced Authentication (MFA). It is reached once a source carries the
 * method E_GW_AUTH_METHOD_AA (the back-end sets it after the post office
 * answered the password login with an OAuth2 redirect). It runs the whole
 * login here, in the user interface: the password (first factor), then the
 * OSP grant page in a WebKit dialog (second factor, e.g. a smart-phone push),
 * then the AdvancedAuthentication login. The resulting session and user info
 * are handed back as credentials, which the data server delivers to every
 * GroupWise back-end process (option 2: one login, one push, shared session).
 */

#define G_LOG_DOMAIN "gw-aa"

#include <glib/gi18n-lib.h>
#include <string.h>

#include <gtk/gtk.h>
#include <webkit2/webkit2.h>

#include <libedataserver/libedataserver.h>
#include <libedataserverui/libedataserverui.h>

#include "e-gw-connection.h"

#include "e-groupwise-credentials-prompter-impl-aa.h"

#define GW_DEFAULT_PORT 7191
/* The (never reached) redirect target the OSP grant ends on: the token comes
 * in its URL fragment. Lower case, since the browser lowercases the host. */
#define GW_REDIRECT_URI "https://localGWClient"
#define GW_REDIRECT_PREFIX "https://localgwclient"

typedef struct _EGroupwiseCredentialsPrompterImplAA {
	ECredentialsPrompterImpl parent;
} EGroupwiseCredentialsPrompterImplAA;

typedef struct _EGroupwiseCredentialsPrompterImplAAClass {
	ECredentialsPrompterImplClass parent_class;
} EGroupwiseCredentialsPrompterImplAAClass;

/* One running prompt */
typedef struct _AaPrompt {
	ECredentialsPrompterImpl *impl;		/* not referenced */
	gpointer prompt_id;

	gchar *host;
	guint16 port;
	gboolean use_ssl;
	gchar *user;
	gchar *password;			/* first factor */

	EGwConnection *cnc;
	GCancellable *cancellable;
	gchar *token;				/* the access token from the second factor */

	/* The grant dialog, shown on the main thread while the login thread waits */
	GtkWidget *dialog;			/* main thread only */
	gboolean cancelled;
} AaPrompt;

GType e_groupwise_credentials_prompter_impl_aa_get_type (void) G_GNUC_CONST;

G_DEFINE_DYNAMIC_TYPE (EGroupwiseCredentialsPrompterImplAA, e_groupwise_credentials_prompter_impl_aa, E_TYPE_CREDENTIALS_PROMPTER_IMPL)

static const gchar *aa_authentication_methods[] = {
	E_GW_AUTH_METHOD_AA,
	NULL
};

static void
aa_prompt_free (AaPrompt *ap)
{
	if (!ap)
		return;
	g_clear_object (&ap->cnc);
	g_clear_object (&ap->cancellable);
	if (ap->token) {
		memset (ap->token, 0, strlen (ap->token));
		g_free (ap->token);
	}
	g_free (ap->host);
	g_free (ap->user);
	if (ap->password) {
		memset (ap->password, 0, strlen (ap->password));
		g_free (ap->password);
	}
	g_free (ap);
}

/* Accept the post office certificate when a CA in the user's directory signed
 * it (same rule as the back-ends). */
static gboolean
aa_accept_certificate (EGwConnection *cnc,
		       GTlsCertificate *certificate,
		       GTlsCertificateFlags errors,
		       gpointer user_data)
{
	AaPrompt *ap = user_data;

	return e_gw_certificate_signed_by_user_ca (certificate, ap->host);
}

/* Reassembles the token for the AdvancedAuthentication login from the OSP
 * redirect fragment "access_token=V&token_type=..&expires_in=..&iss=..": the
 * value of access_token first, then the other parameters verbatim. */
static gchar *
aa_reassemble_token (const gchar *fragment)
{
	gchar **parts;
	gchar *access = NULL;
	GString *rest;
	gchar *token;
	guint i;

	if (!fragment || !*fragment)
		return NULL;

	parts = g_strsplit (fragment, "&", -1);
	rest = g_string_new ("");

	for (i = 0; parts && parts[i]; i++) {
		if (g_str_has_prefix (parts[i], "access_token="))
			access = g_strdup (parts[i] + strlen ("access_token="));
		else if (*parts[i]) {
			g_string_append_c (rest, '&');
			g_string_append (rest, parts[i]);
		}
	}

	g_strfreev (parts);

	if (!access || !*access) {
		g_free (access);
		g_string_free (rest, TRUE);
		return NULL;
	}

	token = g_strconcat (access, rest->str, NULL);
	g_free (access);
	g_string_free (rest, TRUE);

	return token;
}

/* ------------------------------------------------------------------ *
 * The grant dialog (second factor), shown on the main thread          *
 * ------------------------------------------------------------------ */

typedef struct _TokenReq {
	AaPrompt *ap;
	gchar *endpoint;
	gchar *clientid;
	gchar *userid;

	GMutex lock;
	GCond cond;
	gboolean done;
	gchar *token;				/* result, owned by the login thread */

	GMainLoop *loop;			/* nested loop while the grant is in flight */
} TokenReq;

static gboolean
aa_decide_policy_cb (WebKitWebView *web_view,
		     WebKitPolicyDecision *decision,
		     WebKitPolicyDecisionType type,
		     gpointer user_data)
{
	TokenReq *req = user_data;
	WebKitNavigationPolicyDecision *nav;
	WebKitNavigationAction *action;
	WebKitURIRequest *request;
	const gchar *uri;

	if (type != WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION &&
	    type != WEBKIT_POLICY_DECISION_TYPE_NEW_WINDOW_ACTION)
		return FALSE;

	nav = WEBKIT_NAVIGATION_POLICY_DECISION (decision);
	action = webkit_navigation_policy_decision_get_navigation_action (nav);
	request = webkit_navigation_action_get_request (action);
	uri = webkit_uri_request_get_uri (request);

	if (uri && g_ascii_strncasecmp (uri, GW_REDIRECT_PREFIX, strlen (GW_REDIRECT_PREFIX)) == 0) {
		const gchar *hash = strchr (uri, '#');

		if (hash && hash[1])
			req->token = aa_reassemble_token (hash + 1);

		webkit_policy_decision_ignore (decision);

		/* Got the token: end the nested loop. The window may never have
		 * been shown (silent grant via the identity provider's grace). */
		if (req->loop && g_main_loop_is_running (req->loop))
			g_main_loop_quit (req->loop);

		return TRUE;
	}

	return FALSE;
}

/* The grant page finished loading without having redirected to our local
 * client: the identity provider wants the user to act (sign in, confirm the
 * push), so reveal the window now. A silent grant redirects first, so this
 * never fires for it and no empty window flashes up. */
static void
aa_load_changed_cb (WebKitWebView *web_view,
		    WebKitLoadEvent load_event,
		    gpointer user_data)
{
	TokenReq *req = user_data;

	if (load_event == WEBKIT_LOAD_FINISHED && !req->token &&
	    req->ap->dialog && !gtk_widget_get_visible (req->ap->dialog))
		gtk_widget_show_all (req->ap->dialog);
}

/* Cancel or window close: end the nested loop with no token. */
static void
aa_dialog_response_cb (GtkDialog *dialog,
		       gint response_id,
		       gpointer user_data)
{
	TokenReq *req = user_data;

	if (req->loop && g_main_loop_is_running (req->loop))
		g_main_loop_quit (req->loop);
}

/* Runs on the main thread (idle), shows the dialog, and signals the waiting
 * login thread with the token (or NULL on cancel/close). */
static gboolean
aa_show_grant_dialog_idle (gpointer user_data)
{
	TokenReq *req = user_data;
	AaPrompt *ap = req->ap;
	ECredentialsPrompter *prompter;
	GtkWindow *parent = NULL;
	GtkWidget *dialog, *content, *scrolled, *web_view;
	gchar *url;

	if (ap->cancelled) {
		g_mutex_lock (&req->lock);
		req->done = TRUE;
		g_cond_signal (&req->cond);
		g_mutex_unlock (&req->lock);
		return G_SOURCE_REMOVE;
	}

	prompter = e_credentials_prompter_impl_get_credentials_prompter (ap->impl);
	if (prompter)
		parent = e_credentials_prompter_get_dialog_parent (prompter);

	dialog = gtk_dialog_new_with_buttons (
		_("GroupWise Advanced Authentication"),
		parent,
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		NULL);
	gtk_window_set_default_size (GTK_WINDOW (dialog), 520, 620);
	ap->dialog = dialog;

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));

	scrolled = gtk_scrolled_window_new (NULL, NULL);
	gtk_widget_set_vexpand (scrolled, TRUE);
	gtk_widget_set_hexpand (scrolled, TRUE);
	gtk_box_pack_start (GTK_BOX (content), scrolled, TRUE, TRUE, 0);

	web_view = webkit_web_view_new ();
	gtk_container_add (GTK_CONTAINER (scrolled), web_view);
	gtk_widget_show_all (scrolled);

	g_signal_connect (web_view, "decide-policy", G_CALLBACK (aa_decide_policy_cb), req);
	g_signal_connect (web_view, "load-changed", G_CALLBACK (aa_load_changed_cb), req);
	g_signal_connect (dialog, "response", G_CALLBACK (aa_dialog_response_cb), req);

	url = g_strconcat (req->endpoint,
		"?response_type=token&client_id=", req->clientid,
		"&parameters=", req->userid,
		"&redirect_uri=", GW_REDIRECT_URI, NULL);
	webkit_web_view_load_uri (WEBKIT_WEB_VIEW (web_view), url);
	g_free (url);

	/* Nested loop, but the window stays hidden: it is shown only if the
	 * grant page finishes loading without redirecting (load-changed), i.e.
	 * when the user actually has to act. A silent grant (grace) redirects
	 * first, the loop ends, and nothing is ever shown. */
	req->loop = g_main_loop_new (NULL, FALSE);
	g_main_loop_run (req->loop);
	g_main_loop_unref (req->loop);
	req->loop = NULL;

	ap->dialog = NULL;
	gtk_widget_destroy (dialog);

	g_mutex_lock (&req->lock);
	req->done = TRUE;
	g_cond_signal (&req->cond);
	g_mutex_unlock (&req->lock);

	return G_SOURCE_REMOVE;
}

/* The token function given to the connection. Called in the login thread;
 * marshals the dialog to the main thread and blocks until it has the token. */
static gchar *
aa_token_cb (EGwConnection *cnc,
	     const gchar *endpoint,
	     const gchar *clientid,
	     const gchar *userid,
	     const gchar *username,
	     gpointer user_data,
	     GError **error)
{
	AaPrompt *ap = user_data;
	TokenReq req;
	gchar *token;

	memset (&req, 0, sizeof (req));
	req.ap = ap;
	req.endpoint = (gchar *) endpoint;
	req.clientid = (gchar *) clientid;
	req.userid = (gchar *) userid;
	g_mutex_init (&req.lock);
	g_cond_init (&req.cond);

	g_main_context_invoke_full (NULL, G_PRIORITY_DEFAULT,
		aa_show_grant_dialog_idle, &req, NULL);

	g_mutex_lock (&req.lock);
	while (!req.done)
		g_cond_wait (&req.cond, &req.lock);
	g_mutex_unlock (&req.lock);

	token = req.token;

	/* Keep a copy: the token becomes the shared credential, but the one
	 * returned here is consumed and freed by the login that called us. */
	if (token && *token) {
		if (ap->token) {
			memset (ap->token, 0, strlen (ap->token));
			g_free (ap->token);
		}
		ap->token = g_strdup (token);
	}

	g_mutex_clear (&req.lock);
	g_cond_clear (&req.cond);

	if (!token && error && !*error)
		g_set_error_literal (error, E_GW_ERROR, E_GW_ERROR_NOT_LOGGED_IN,
			_("The second authentication factor was not completed"));

	return token;
}

/* ------------------------------------------------------------------ *
 * The login, run in a worker thread                                   *
 * ------------------------------------------------------------------ */

static void
aa_login_thread (GTask *task,
		 gpointer source_object,
		 gpointer task_data,
		 GCancellable *cancellable)
{
	AaPrompt *ap = task_data;
	GError *local_error = NULL;

	if (e_gw_connection_login_sync (ap->cnc, ap->user, ap->password, ap->cancellable, &local_error))
		g_task_return_boolean (task, TRUE);
	else
		g_task_return_error (task, local_error);
}

static void
aa_login_done (GObject *source_object,
	       GAsyncResult *result,
	       gpointer user_data)
{
	AaPrompt *ap = user_data;
	GError *local_error = NULL;

	if (g_task_propagate_boolean (G_TASK (result), &local_error) && ap->token && *ap->token) {
		ENamedParameters *creds = e_named_parameters_new ();

		/* Stash the token for the in-process camel mail store (same
		 * process), which logs in with it instead of a second prompt. */
		e_gw_connection_aa_token_cache_put (ap->host, ap->user, ap->token);

		/* Share the access token (one push): each back-end logs in with
		 * it to get its own session. The first factor rides along so a
		 * later re-login does not ask for the password again. */
		e_named_parameters_set (creds, E_GW_CRED_TOKEN, ap->token);
		if (ap->password && *ap->password)
			e_named_parameters_set (creds, E_SOURCE_CREDENTIAL_PASSWORD, ap->password);

		e_credentials_prompter_impl_prompt_finish (ap->impl, ap->prompt_id, creds);
		e_named_parameters_free (creds);
	} else {
		/* Cancel or failure: hand back nothing (the prompter stops) */
		e_credentials_prompter_impl_prompt_finish (ap->impl, ap->prompt_id, NULL);
		g_clear_error (&local_error);
	}

	aa_prompt_free (ap);
}

/* ------------------------------------------------------------------ *
 * The first factor: reuse the delivered password, else ask for it     *
 * ------------------------------------------------------------------ */

static gchar *
aa_ask_password (AaPrompt *ap)
{
	ECredentialsPrompter *prompter;
	GtkWindow *parent = NULL;
	GtkWidget *dialog, *content, *grid, *label, *entry;
	gchar *password = NULL;

	prompter = e_credentials_prompter_impl_get_credentials_prompter (ap->impl);
	if (prompter)
		parent = e_credentials_prompter_get_dialog_parent (prompter);

	dialog = gtk_dialog_new_with_buttons (
		_("GroupWise Advanced Authentication"),
		parent,
		GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT,
		_("_Cancel"), GTK_RESPONSE_CANCEL,
		_("_OK"), GTK_RESPONSE_OK,
		NULL);
	gtk_dialog_set_default_response (GTK_DIALOG (dialog), GTK_RESPONSE_OK);

	content = gtk_dialog_get_content_area (GTK_DIALOG (dialog));
	grid = gtk_grid_new ();
	gtk_grid_set_row_spacing (GTK_GRID (grid), 6);
	gtk_grid_set_column_spacing (GTK_GRID (grid), 6);
	gtk_container_set_border_width (GTK_CONTAINER (grid), 12);
	gtk_box_pack_start (GTK_BOX (content), grid, TRUE, TRUE, 0);

	label = gtk_label_new (_("Password (first factor):"));
	gtk_grid_attach (GTK_GRID (grid), label, 0, 0, 1, 1);

	entry = gtk_entry_new ();
	gtk_entry_set_visibility (GTK_ENTRY (entry), FALSE);
	gtk_entry_set_activates_default (GTK_ENTRY (entry), TRUE);
	gtk_widget_set_hexpand (entry, TRUE);
	gtk_grid_attach (GTK_GRID (grid), entry, 1, 0, 1, 1);

	gtk_widget_show_all (dialog);

	if (gtk_dialog_run (GTK_DIALOG (dialog)) == GTK_RESPONSE_OK) {
		const gchar *text = gtk_entry_get_text (GTK_ENTRY (entry));

		if (text && *text)
			password = g_strdup (text);
	}

	gtk_widget_destroy (dialog);

	return password;
}

/* ------------------------------------------------------------------ *
 * ECredentialsPrompterImpl methods                                    *
 * ------------------------------------------------------------------ */

static void
aa_process_prompt (ECredentialsPrompterImpl *prompter_impl,
		   gpointer prompt_id,
		   ESource *auth_source,
		   ESource *cred_source,
		   const gchar *error_text,
		   const ENamedParameters *credentials)
{
	AaPrompt *ap;
	ESourceAuthentication *auth_ext;
	GTask *task;
	const gchar *delivered;

	if (!e_source_has_extension (cred_source, E_SOURCE_EXTENSION_AUTHENTICATION)) {
		e_credentials_prompter_impl_prompt_finish (prompter_impl, prompt_id, NULL);
		return;
	}

	auth_ext = e_source_get_extension (cred_source, E_SOURCE_EXTENSION_AUTHENTICATION);

	ap = g_new0 (AaPrompt, 1);
	ap->impl = prompter_impl;
	ap->prompt_id = prompt_id;
	ap->host = e_source_authentication_dup_host (auth_ext);
	ap->port = e_source_authentication_get_port (auth_ext);
	if (!ap->port)
		ap->port = GW_DEFAULT_PORT;
	ap->user = e_source_authentication_dup_user (auth_ext);
	ap->use_ssl = TRUE;
	if (e_source_has_extension (cred_source, E_SOURCE_EXTENSION_SECURITY)) {
		ESourceSecurity *sec = e_source_get_extension (cred_source, E_SOURCE_EXTENSION_SECURITY);

		ap->use_ssl = e_source_security_get_secure (sec);
	}
	ap->cancellable = g_cancellable_new ();

	/* First factor: use the delivered password, else ask once */
	delivered = credentials ? e_named_parameters_get (credentials, E_SOURCE_CREDENTIAL_PASSWORD) : NULL;
	if (delivered && *delivered)
		ap->password = g_strdup (delivered);
	else
		ap->password = aa_ask_password (ap);

	if (!ap->password || !*ap->password) {
		e_credentials_prompter_impl_prompt_finish (prompter_impl, prompt_id, NULL);
		aa_prompt_free (ap);
		return;
	}

	ap->cnc = e_gw_connection_new (ap->host, ap->port, ap->use_ssl);
	e_gw_connection_set_certificate_func (ap->cnc, aa_accept_certificate, ap, NULL);
	e_gw_connection_set_aa_token_func (ap->cnc, aa_token_cb, ap, NULL);

	task = g_task_new (prompter_impl, ap->cancellable, aa_login_done, ap);
	g_task_set_task_data (task, ap, NULL);
	g_task_run_in_thread (task, aa_login_thread);
	g_object_unref (task);
}

static void
aa_cancel_prompt (ECredentialsPrompterImpl *prompter_impl,
		  gpointer prompt_id)
{
	/* Best effort: the running prompt's AaPrompt is not tracked here; the
	 * dialog's own Cancel button lets the user abort. A fuller cancel can
	 * be added with a prompt registry if needed. */
}

static void
e_groupwise_credentials_prompter_impl_aa_class_init (EGroupwiseCredentialsPrompterImplAAClass *class)
{
	ECredentialsPrompterImplClass *impl_class;

	impl_class = E_CREDENTIALS_PROMPTER_IMPL_CLASS (class);
	impl_class->authentication_methods = aa_authentication_methods;
	impl_class->process_prompt = aa_process_prompt;
	impl_class->cancel_prompt = aa_cancel_prompt;
}

static void
e_groupwise_credentials_prompter_impl_aa_class_finalize (EGroupwiseCredentialsPrompterImplAAClass *class)
{
}

static void
e_groupwise_credentials_prompter_impl_aa_init (EGroupwiseCredentialsPrompterImplAA *impl)
{
}

void
e_groupwise_credentials_prompter_impl_aa_type_register (GTypeModule *type_module)
{
	e_groupwise_credentials_prompter_impl_aa_register_type (type_module);
}
