/*
 * e-groupwise-offline-prep.h: prepare a GroupWise account for work offline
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

#ifndef E_GROUPWISE_OFFLINE_PREP_H
#define E_GROUPWISE_OFFLINE_PREP_H

#include <camel/camel.h>
#include <shell/e-shell-view.h>

G_BEGIN_DECLS

/* Asks what to take along and gets it in the background: the messages of
 * the last days, the calendars, the address books of the account (the
 * mail account source of @store) */
void		e_groupwise_offline_prep_show	(EShellView *shell_view,
						 CamelStore *store,
						 ESource *account);

G_END_DECLS

#endif /* E_GROUPWISE_OFFLINE_PREP_H */
