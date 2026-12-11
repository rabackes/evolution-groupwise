#!/bin/sh
# Opens the TCP port at which the GroupWise server tells Evolution at once
# about changes in the mailbox (account option "Let the server tell at once,
# on port … of this computer"). Evolution opens it itself when it runs
# from a distribution package; in a Flatpak it cannot change the firewall of
# the computer, so this script does it, run on the computer itself (not in
# the Flatpak) by a user who may become administrator.
#
# Usage: evolution-groupwise-open-port.sh [PORT]      (default 5221)
#        evolution-groupwise-open-port.sh --close [PORT]
#
# Knows firewalld (openSUSE, Fedora, …) and ufw (Ubuntu, Debian, …).
#
# Copyright (C) 2026 bond Software Entwicklung GmbH
# SPDX-License-Identifier: LGPL-2.1-or-later

set -eu

case "${LC_ALL:-${LC_MESSAGES:-${LANG:-}}}" in
	de*) de=1 ;;
	*) de= ;;
esac

say () {	# say "English" "Deutsch"
	if [ -n "$de" ]; then printf '%s\n' "$2"; else printf '%s\n' "$1"; fi
}

action=open
if [ "${1:-}" = "--close" ]; then
	action=close
	shift
fi
case "${1:-}" in
	-h|--help)
		say "Usage: $0 [--close] [PORT]   (default port 5221)" \
		    "Aufruf: $0 [--close] [PORT]   (Vorgabe: Port 5221)"
		exit 0 ;;
esac
port="${1:-5221}"
case "$port" in
	''|*[!0-9]*) say "Not a port number: $port" "Keine Portnummer: $port"; exit 2 ;;
esac
if [ "$port" -lt 1 ] || [ "$port" -gt 65535 ]; then
	say "Not a port number: $port" "Keine Portnummer: $port"
	exit 2
fi

if [ -e /.flatpak-info ]; then
	say "Run this script on the computer itself, not inside a Flatpak." \
	    "Führen Sie dieses Skript direkt auf dem Rechner aus, nicht in einem Flatpak."
	exit 1
fi

# As administrator: directly when root, else through sudo
if [ "$(id -u)" -eq 0 ]; then
	as_root () { "$@"; }
elif command -v sudo >/dev/null 2>&1; then
	as_root () { sudo "$@"; }
else
	say "Run this script as root (sudo is missing)." \
	    "Führen Sie dieses Skript als root aus (sudo fehlt)."
	exit 1
fi

if command -v firewall-cmd >/dev/null 2>&1 && as_root firewall-cmd --state >/dev/null 2>&1; then
	if [ "$action" = open ]; then
		# For good and for the running firewall
		as_root firewall-cmd --quiet --permanent --add-port="$port/tcp"
		as_root firewall-cmd --quiet --add-port="$port/tcp"
	else
		as_root firewall-cmd --quiet --permanent --remove-port="$port/tcp"
		as_root firewall-cmd --quiet --remove-port="$port/tcp"
	fi
elif command -v ufw >/dev/null 2>&1; then
	if ! as_root ufw status | grep -q "Status: active"; then
		say "The firewall (ufw) is not active: port $port needs nothing." \
		    "Die Firewall (ufw) ist nicht aktiv: Port $port braucht nichts."
		exit 0
	fi
	if [ "$action" = open ]; then
		as_root ufw allow "$port/tcp" comment "GroupWise events for Evolution" >/dev/null
	else
		as_root ufw delete allow "$port/tcp" >/dev/null
	fi
elif command -v firewall-cmd >/dev/null 2>&1; then
	say "firewalld is installed but not running: port $port needs nothing." \
	    "firewalld ist installiert, läuft aber nicht: Port $port braucht nichts."
	exit 0
else
	say "Neither firewalld nor ufw found. Let TCP port $port in with the firewall this computer uses." \
	    "Weder firewalld noch ufw gefunden. Lassen Sie TCP-Port $port in der Firewall herein, die dieser Rechner verwendet."
	exit 1
fi

if [ "$action" = open ]; then
	say "TCP port $port is open. It may take a few minutes until the server tells changes at once." \
	    "TCP-Port $port ist offen. Es kann einige Minuten dauern, bis der Server Änderungen sofort meldet."
else
	say "TCP port $port is closed again." \
	    "TCP-Port $port ist wieder geschlossen."
fi
