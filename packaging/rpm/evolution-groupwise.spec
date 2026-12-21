#
# spec file for package evolution-groupwise
#
# Copyright (c) 2026 bond Software Entwicklung GmbH
#
# SPDX-License-Identifier: LGPL-2.1-or-later
#
# Builds on openSUSE (Tumbleweed, Leap 16) and Fedora: evolution-data-server
# and Evolution 3.52 or later are needed (Leap 15 has 3.42: too old).
#

Name:           evolution-groupwise
Version:        1.3.1
Release:        0
Summary:        GroupWise mailboxes in Evolution
License:        LGPL-2.1-or-later
Group:          Productivity/Networking/Email/Clients
# The repository address is still to be decided
URL:            https://github.com/rabackes/evolution-groupwise
Source0:        %{url}/archive/refs/tags/v%{version}.tar.gz#/%{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.16
BuildRequires:  gcc
BuildRequires:  pkgconfig
BuildRequires:  python3
BuildRequires:  openssl
%if 0%{?suse_version}
BuildRequires:  gettext-tools
%else
BuildRequires:  gettext
%endif
BuildRequires:  pkgconfig(camel-1.2) >= 3.52
BuildRequires:  pkgconfig(libedataserver-1.2) >= 3.52
BuildRequires:  pkgconfig(libebackend-1.2) >= 3.52
BuildRequires:  pkgconfig(libebook-1.2) >= 3.52
BuildRequires:  pkgconfig(libebook-contacts-1.2) >= 3.52
BuildRequires:  pkgconfig(libedata-book-1.2) >= 3.52
BuildRequires:  pkgconfig(libecal-2.0) >= 3.52
BuildRequires:  pkgconfig(libedata-cal-2.0) >= 3.52
BuildRequires:  pkgconfig(evolution-mail-3.0) >= 3.52
BuildRequires:  pkgconfig(evolution-shell-3.0) >= 3.52
BuildRequires:  pkgconfig(evolution-calendar-3.0) >= 3.52
BuildRequires:  pkgconfig(libsoup-3.0)
BuildRequires:  pkgconfig(libxml-2.0)
BuildRequires:  pkgconfig(json-glib-1.0)
BuildRequires:  pkgconfig(libical-glib)
BuildRequires:  pkgconfig(gio-unix-2.0)

Requires:       evolution >= 3.52
Requires:       evolution-data-server >= 3.52

%description
Access to GroupWise mailboxes from Evolution through the SOAP interface of
the GroupWise Post Office Agent: mail, address books, calendar, tasks and
notes, with invitations answered and sent by GroupWise itself.

Contains the Camel provider, the address book and calendar modules for
evolution-data-server, the collection module of the source registry, the
Evolution module with the GroupWise settings and a diagnostic command
line tool.

%if 0%{?suse_version}
%lang_package
%endif

%prep
%autosetup

%build
%cmake
%cmake_build

%install
%cmake_install
%find_lang %{name}

%check
# The tests start a mock POA on 127.0.0.1
%ctest

%if 0%{?suse_version}
%files
%else
%files -f %{name}.lang
%endif
%license COPYING
%doc README.md README.de.md
%{_libdir}/evolution-data-server/camel-providers/libcamelgroupwise.so
%{_libdir}/evolution-data-server/camel-providers/libcamelgroupwise.urls
%{_libdir}/evolution-data-server/addressbook-backends/libebookbackendgroupwise.so
%{_libdir}/evolution-data-server/calendar-backends/libecalbackendgroupwise.so
%{_libdir}/evolution-data-server/registry-modules/module-groupwise-backend.so
%{_libdir}/evolution/modules/module-groupwise-configuration.so
%dir %{_libdir}/evolution-groupwise
%{_libdir}/evolution-groupwise/libegroupwise.so
%{_libdir}/evolution-groupwise/libegroupwise-eds.so
%{_libdir}/evolution-groupwise/gw-cli

%if 0%{?suse_version}
%files lang -f %{name}.lang
%endif

%changelog
* Mon Dec 21 2026 Rainer Backes <rbackes@bond.de> - 1.3.1-0
- With Advanced Authentication, logins no longer trigger the smartphone
  push of the default chain by themselves: the identity provider's
  window shows the chain chooser first, as in GroupWise Web and the
  GroupWise client (1.3.0 sent one push per login, a push storm for
  accounts with a smartphone chain).
- One second factor covers the whole account again: right after it, all
  GroupWise calendars, task/memo lists and address books of the account
  are connected, so opening one later no longer asks again.

* Wed Dec 17 2026 Rainer Backes <rbackes@bond.de> - 1.3.0-0
- GroupWise post offices with Advanced Authentication (a second factor
  besides the password) are supported. Evolution detects it and switches
  the account's login method by itself; a single confirmation covers the
  whole account (mail, calendars, address books, settings).
- Logins within the server's grace period are silent, without a window; a
  session that has expired re-authenticates on its own when a calendar,
  the contacts or the settings are next opened.
- Post offices without Advanced Authentication keep logging in with the
  password alone, unchanged.

* Tue Dec 15 2026 Rainer Backes <rbackes@bond.de> - 1.2.0-0
- Large attachments can be sent as links to an OpenText Filr server
  (GroupWise Settings, Filr tab): on sending above the account's limit,
  with Options > Attachments as Filr Links, or for single attachments from
  their context menu. The links expire as the Filr administration sets.
- Filr: the GroupWise password is used when the Filr user is the same;
  missing intermediate certificates are fetched; a self-signed
  certificate can be accepted, as for the post office.
- Evolution deletes files in Filr whose links have expired, once a day:
  Filr keeps them otherwise.
- Manual: font size of the folder tree and the message list.

* Sun Dec 13 2026 Rainer Backes <rbackes@bond.de> - 1.1.0-0
- Signed and encrypted messages (S/MIME and PGP) can be sent, with
  Evolution's own signing and encryption. Recipients on the Internet get
  the message unchanged, so the signature stays valid; recipients with
  the GroupWise client verify or decrypt S/MIME messages there.
- Manual: setting up S/MIME certificates and PGP keys.

* Sat Dec 12 2026 Rainer Backes <rbackes@bond.de> - 1.0.0-0
- The password never goes over the network unencrypted: Evolution checks
  whether the post office requires SSL before logging in, and the account
  keeps SSL. An unreachable post office is reported after ten seconds.
- GroupWise send options in the composer: private, classification,
  categories, reply requested, expiry, delayed delivery, hidden subject,
  notification on deletion. Received messages show the sender's options.
- Prepare for Offline Work, like Hit the Road in the GroupWise client: loads
  the messages of the last days and syncs calendars and address books.
- Delete and Purge (Shift+Delete) removes messages at once, without the
  Trash.
- Delegate and Delete for invitations, in the Mailbox and in the calendar.
- Adding a signature in the GroupWise Settings works; it goes to GroupWise.
- Server functions of the calendar and contacts views found no password.
- Flatpak extension for Evolution from Flathub.
- Manual with screenshots, in German and English.

* Sat Nov 28 2026 Rainer Backes <rbackes@bond.de> - 0.11.4-0
- Invitations can be accepted, accepted tentatively, declined or declined
  with a message right from the context menu of the message list.
- The invitation view no longer picks the copy of a meeting in a proxy
  calendar when the meeting is in one of your own calendars.
- The delivery status shows the comment of an acceptance or a decline.

* Thu Nov 19 2026 Rainer Backes <rbackes@bond.de> - 0.11.3-0
- Reply to All no longer drops recipients who are in your GroupWise proxy
  list, even without a local proxy account configured for them (issue #3).

* Wed Nov 11 2026 Rainer Backes <rbackes@bond.de> - 0.11.2-0
- Development: podman containers (containers/<distro>/build.sh and
  lint.sh) build and lint the package on Fedora, openSUSE Tumbleweed,
  Ubuntu, Debian 13 and openSUSE Leap 16 without separate machines or
  virtual machines; Arch Linux is covered through the existing, already
  validated packaging/arch/PKGBUILD. No change to the installed
  package itself.

* Sat Nov 07 2026 Rainer Backes <rbackes@bond.de> - 0.11.1-0
- Replies are linked to the message they answer: GroupWise marks the original
  replied and shows the reply under it in the discussion thread (issue #1).

* Tue Oct 13 2026 Rainer Backes <rbackes@bond.de> - 0.11.0-0
- Proxy calendars can be added in Evolution: "Add Proxy Calendar…" in the
  context menu of a calendar shows the whole calendar of a user or resource of
  the proxy list below the own account. Such a calendar is kept in Evolution
  only; it is renamed and removed from its context menu.
- Proxy calendars, those made in the GroupWise client as well, are written as
  far as the other user granted it.
- Senders: the mailboxes the user is proxy of (users and resources) can be
  chosen in "From" of the own account; the message goes out of that mailbox.
- Sharing: the owner of a shared mail folder can transfer its ownership to a
  user who accepted the share ("Transfer Ownership…" on the share page); that
  user is asked whether to take it over.

* Mon Oct 12 2026 Rainer Backes <rbackes@bond.de> - 0.10.0-0
- Calendars and address books are made, renamed and deleted from Evolution:
  its dialogs for a new calendar or address book offer the GroupWise account,
  "Rename…" is in the context menus, deleting asks first.
- Recurring appointments: a series that carries its rule shows as one
  recurring event, with exceptions for appointments that are gone, moved or
  changed by themselves. Changes and deletions are for this appointment, this
  and the following ones, or all; the days excluded from a new series are
  kept.
- The busy-time warning asks first which appointments of a series a change is
  for and checks those; a window says that a series is being saved.
- GroupWise settings: the page "Mailbox and Password" with the size of the
  mailbox, what the folders hold, and the change of the password.
- The folder list shows the unread messages of every folder, not of the
  Mailbox alone.
- Phone messages can be written: File > New > Phone Message.
- The composer's "Request Read Receipt" asks GroupWise to mail the sender when
  a recipient opens the message.
- After a change only the calendar concerned is read anew; an appointment
  still being written (Work In Progress) no longer shows in the calendar; in
  the editor the end follows a changed start.
- Manual: a comparison with the GroupWise client (chapter 10).

* Mon Oct 12 2026 Rainer Backes <rbackes@bond.de> - 0.9.3-0
- Sharing mail folders: the page "Sharing" of the folder properties (context
  menu "Sharing…") lists the users a folder is shared with, how far they got
  and their rights, adds and removes users (chosen from the system address
  book), and applies with a button of its own; new users get the notification
  with subject and text.
- Accepting a shared folder: a double click on the notification (or the
  Message menu) opens "Install Shared Folder" with sender, text and rights,
  and asks for name, description and position.
- Sharing and accepting also work in proxy accounts, as needed for resources.
- Sharing calendars: "Sharing…" in the context menu of an own subcalendar
  opens the same page in a dialog; a calendar notification opens "Install
  Shared Calendar". A calendar shared to the user is written as far as its
  owner granted it (add, edit, delete), appointments without attendees only.
- Sharing address books: "Sharing…" in the context menu of a personal
  address book; a notification opens "Install Shared Address Book". A book
  shared for reading only is read-only.
- Folders shared to the user: the rights add and delete are checked with a
  clear message; GroupWise messages, which the POA does not hand out as RFC
  822 there, are built from the item and its attachments.
- Shared folders carry Evolution's shared-by-me and shared-to-me icons in the
  folder list.
- Events port: the question about the firewall no longer comes when the
  server reaches the port and merely left out a message.

* Sat Oct 10 2026 Rainer Backes <rbackes@bond.de> - 0.9.2-0
- Calendar: deleting an own meeting "only for me" takes it out of the own
  calendar and leaves it to the attendees; it stays in the Sent Items with the
  answers and can still be retracted. The button of Evolution's question says
  so for GroupWise calendars.
- The dialog to pick recipients and attendees gets the entry "Automatic", which
  searches all address books marked for autocompletion at once.
- New meetings, tasks and memos made outside their view go to the main account
  instead of a proxy account whose calendar happens to be selected; the main
  account's calendar and lists become Evolution's defaults where those were
  still "On This Computer". The organizer shows with the name.
- Phone messages show caller, company, number and what the caller wants above
  the text. New all-day appointments are free, as in the GroupWise client.
- The lookup of a place among the attendees no longer blocks Evolution. Manual:
  the names of the items in GroupWise and Evolution.

* Sat Oct 10 2026 Rainer Backes <rbackes@bond.de> - 0.9.1-0
- Calendars, task and memo lists follow the events of the mailbox: what is
  made, changed, deleted, accepted or completed in another client shows within
  seconds while Evolution runs, with the account option for the events.
- The background tasks of the Evolution module (signatures, options of proxy
  accounts, rules, the question about the port) start with whichever view
  Evolution starts in, not only with the mail view.
- Manual: cloned machines share the machine ID and take each other's events.

* Sat Oct 10 2026 Rainer Backes <rbackes@bond.de> - 0.9.0-0
- Mail: changes of the mailbox from the events of the POA (GroupWise Web
  Services Events). New account option: Evolution asks the server every so many
  seconds what happened in the mailbox; new mail and what other clients do
  (read, delete, move) shows within the interval, also in proxy accounts.
- Second option: the server tells at once, on a port of the computer; changes
  show within a second or two. Evolution notices when the messages do not
  arrive and offers to open the port in the firewall.
- Proxy accounts take both options over from the main account.

* Fri Oct 09 2026 Rainer Backes <rbackes@bond.de> - 0.8.2-0
- Deleting an own meeting asks, as the GroupWise client does, whether it is
  retracted from the attendees' mailboxes too, with a retraction comment.

* Wed Sep 30 2026 Rainer Backes <rbackes@bond.de> - 0.8.1-0
- Rule editor: existing conditions show only the fields of their kind.
- Manual: screenshots of the GroupWise Settings, trusting the POA certificate
  as the normal way, the CA for administrators.

* Wed Sep 30 2026 Rainer Backes <rbackes@bond.de> - 0.8.0-0
- Sent Items: Delivery Status… shows what happened at each recipient
  (delivered, opened, deleted, accepted …); Retract… takes messages back from
  the recipients; Resend… opens a message to send it anew and asks whether the
  original is retracted.
- The follow-up flag of a mail is the GroupWise Tasklist, both ways, with due
  date and completion.
- Tasks: a completed task starts on the day it was given.
- Junk Mail settings: the context menu of a list moves entries onto the other
  lists.

* Wed Sep 30 2026 Rainer Backes <rbackes@bond.de> - 0.7.0-0
- Appointment editor: tab Travel Time with the red car of the GroupWise client
  — preparation and travel time before and after an appointment; set, changed
  and taken away as in the GroupWise client, the user's own (not sent to
  attendees). Moving an appointment takes it along.
- New meetings have the owner of the calendar as an accepted attendee, as in
  the GroupWise client; sent meetings show with their own copy.
- Saving an appointment warns about busy time it overlaps in the own calendars,
  travel times included.
- Meetings the user takes part in show once, not again in proxy calendars; the
  tooltip names the owner of proxy appointments and the attendees' answers.
- Resources are invited like attendees, with their name; a place gives a
  meeting without location its name as location.

* Tue Sep 29 2026 Rainer Backes <rbackes@bond.de> - 0.6.0-0
- GroupWise Settings: tab Rules — the rules of the mailbox with an editor of
  the GroupWise client's scope (events, item types, conditions on the client's
  fields, actions); run a rule now.
- Account options: Evolution runs the Startup/Exit and Open/Close Folder rules,
  which the POA leaves to the client (off by default).

* Tue Sep 29 2026 Rainer Backes <rbackes@bond.de> - 0.5.0-0
- Proxy accounts as accounts of their own, with the other user's calendars
  (unselected at first, writable by the granted rights), task and memo lists
  and personal address books.
- GroupWise Settings: tab Proxy Access (who may open the own mailbox, with the
  rights of the GroupWise client) and tab Signatures.
- Signatures: the GroupWise signatures in Evolution, edits go back to
  GroupWise; the GroupWise default is the account's signature.
- Folder list: system folders first in the GroupWise order; shared folders
  whose parent is gone are hidden.

* Tue Sep 29 2026 Rainer Backes <rbackes@bond.de> - 0.4.0-0
- GroupWise Settings window (account context menu) with the tabs Out of Office,
  Junk Mail and Proxy Access; replaces the Junk Mail page of the account
  editor.
- Junk mail submenu: trust, junk or block the sender or its domain.
- "Add Sender to Address Book" in the message context menu.
- Proxy accounts: other users' mailboxes as accounts of their own (grey),
  reading and sending in their name with the granted rights.
- HTML bodies go out as UTF-8 (umlauts in the GroupWise client).
- System folders under their localized names.

* Mon Sep 28 2026 Rainer Backes <rbackes@bond.de> - 0.3.0-0
- Junk: the Junk Mail folder of GroupWise is Evolution's junk folder; marking
  junk / not junk teaches GroupWise's junk and trust lists.
- Account editor page "Junk Mail" with the junk mail settings and lists.

* Mon Sep 28 2026 Rainer Backes <rbackes@bond.de> - 0.2.0-0
- Forward as attachment sends the GroupWise item itself.
- Subjects changed in GroupWise; SOAP API version 1.15.
- Trash: Restore, emptying drops still-linked messages.
- Subcalendars, proxy and shared calendars as calendars of their own; moving
  appointments between them; properties dialog; calendar order.
- GroupWise categories as labels (mail) and categories (calendar).
- New series get the right number of appointments.

* Sun Sep 27 2026 Rainer Backes <rbackes@bond.de> - 0.1.0-0
- First package: mail, contacts, calendar, tasks and notes; account assistant;
  German translation.
